#include "core/gpu.hpp"

#include <SDL3/SDL.h>

#include <cstring>

#include "core/cube.hpp"

namespace ecumene {

namespace {

[[noreturn]] void fail(const std::string &what)
{
    throw GpuError(what + ": " + SDL_GetError());
}

struct FaceUniforms {
    int32_t face;
    int32_t size;
    int32_t pad[2];
};

}   // namespace

std::unique_ptr<Device> Device::create_headless(const std::string &driver)
{
    // The offscreen video driver gives Vulkan a headless surface extension, so
    // a bake needs no display (and never opens a window on one).
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_InitSubSystem(SDL_INIT_VIDEO))
        fail("SDL video (offscreen)");

    std::unique_ptr<Device> d(new Device);
    d->device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false,
                                     driver.empty() ? nullptr : driver.c_str());
    if (!d->device_)
        fail("no GPU device");
    d->driver_ = SDL_GetGPUDeviceDriver(d->device_);
    SDL_PropertiesID props = SDL_GetGPUDeviceProperties(d->device_);
    const char *name = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, "");
    d->name_ = name ? name : "";
    return d;
}

Device::~Device()
{
    if (device_)
        SDL_DestroyGPUDevice(device_);
}

FaceImage::FaceImage(Device &device, int size) : device_(device), size_(size)
{
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    info.format = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT;
    info.usage = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_READ |
                 SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = static_cast<Uint32>(size);
    info.height = static_cast<Uint32>(size);
    info.layer_count_or_depth = CUBE_FACES;
    info.num_levels = 1;
    texture_ = SDL_CreateGPUTexture(device_.sdl(), &info);
    if (!texture_)
        fail("face image");
}

FaceImage::~FaceImage()
{
    SDL_ReleaseGPUTexture(device_.sdl(), texture_);
}

std::vector<float> FaceImage::read() const
{
    const std::size_t face_bytes = static_cast<std::size_t>(size_) * size_ * 4 * sizeof(float);
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tinfo.size = static_cast<Uint32>(face_bytes * CUBE_FACES);
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(device_.sdl(), &tinfo);
    if (!transfer)
        fail("readback buffer");

    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device_.sdl());
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    for (int f = 0; f < CUBE_FACES; ++f) {
        SDL_GPUTextureRegion region{};
        region.texture = texture_;
        region.layer = static_cast<Uint32>(f);
        region.w = static_cast<Uint32>(size_);
        region.h = static_cast<Uint32>(size_);
        region.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = transfer;
        dst.offset = static_cast<Uint32>(face_bytes * f);
        SDL_DownloadFromGPUTexture(copy, &region, &dst);
    }
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (!fence)
        fail("readback submit");
    SDL_WaitForGPUFences(device_.sdl(), true, &fence, 1);
    SDL_ReleaseGPUFence(device_.sdl(), fence);

    std::vector<float> out(face_bytes * CUBE_FACES / sizeof(float));
    void *mapped = SDL_MapGPUTransferBuffer(device_.sdl(), transfer, false);
    if (!mapped)
        fail("readback map");
    std::memcpy(out.data(), mapped, face_bytes * CUBE_FACES);
    SDL_UnmapGPUTransferBuffer(device_.sdl(), transfer);
    SDL_ReleaseGPUTransferBuffer(device_.sdl(), transfer);
    return out;
}

FaceKernel::FaceKernel(Device &device, const char *shader, int num_outputs, int threads)
    : device_(device), num_outputs_(num_outputs), threads_(threads)
{
    ShaderCode code = embedded_shader(shader);
    if (!code.data)
        throw GpuError(std::string("no embedded shader named ") + shader);
    SDL_GPUComputePipelineCreateInfo info{};
    info.code = code.data;
    info.code_size = code.size;
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.num_readwrite_storage_textures = static_cast<Uint32>(num_outputs);
    info.num_uniform_buffers = 2;
    info.threadcount_x = static_cast<Uint32>(threads);
    info.threadcount_y = static_cast<Uint32>(threads);
    info.threadcount_z = 1;
    pipeline_ = SDL_CreateGPUComputePipeline(device_.sdl(), &info);
    if (!pipeline_)
        fail(std::string("compute pipeline ") + shader);
}

FaceKernel::~FaceKernel()
{
    SDL_ReleaseGPUComputePipeline(device_.sdl(), pipeline_);
}

void FaceKernel::run(const std::vector<FaceImage *> &outputs, const void *params, std::size_t params_size)
{
    if (static_cast<int>(outputs.size()) != num_outputs_)
        throw GpuError("kernel given the wrong number of outputs");
    const int size = outputs.at(0)->size();
    const Uint32 groups = static_cast<Uint32>((size + threads_ - 1) / threads_);
    static const unsigned char no_params[16] = {};

    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device_.sdl());
    for (int f = 0; f < CUBE_FACES; ++f) {
        std::vector<SDL_GPUStorageTextureReadWriteBinding> bindings(outputs.size());
        for (std::size_t k = 0; k < outputs.size(); ++k) {
            bindings[k] = {};
            bindings[k].texture = outputs[k]->sdl();
            bindings[k].layer = static_cast<Uint32>(f);
        }
        SDL_GPUComputePass *pass =
            SDL_BeginGPUComputePass(cmd, bindings.data(), static_cast<Uint32>(bindings.size()), nullptr, 0);
        SDL_BindGPUComputePipeline(pass, pipeline_);
        FaceUniforms face{f, size, {0, 0}};
        SDL_PushGPUComputeUniformData(cmd, 0, &face, sizeof face);
        if (params)
            SDL_PushGPUComputeUniformData(cmd, 1, params, static_cast<Uint32>(params_size));
        else
            SDL_PushGPUComputeUniformData(cmd, 1, no_params, sizeof no_params);
        SDL_DispatchGPUCompute(pass, groups, groups, 1);
        SDL_EndGPUComputePass(pass);
    }
    if (!SDL_SubmitGPUCommandBuffer(cmd))
        fail("compute submit");
}

}   // namespace ecumene
