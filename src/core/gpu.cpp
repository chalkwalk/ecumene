#include "core/gpu.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>

#include "core/cube.hpp"

namespace ecumene {

namespace {

[[noreturn]] void fail(const std::string &what)
{
    throw GpuError(what + ": " + SDL_GetError());
}

constexpr int FLUSH_EVERY = 256;   // dispatches per submission

struct FaceUniforms {
    int32_t face;
    int32_t size;
    uint32_t count;
    int32_t pad;
};

SDL_GPUTextureFormat sdl_format(Format f)
{
    switch (f) {
    case Format::RGBA32F: return SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT;
    case Format::RGBA16F: return SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    case Format::RGBA8: return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    case Format::R32F: return SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
    default: return SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
    }
}

std::size_t texel_bytes(Format f)
{
    switch (f) {
    case Format::RGBA32F: return 16;
    case Format::RGBA16F: return 8;
    case Format::RGBA8: return 4;
    case Format::R32F: return 4;
    default: return 2;
    }
}

float half_to_float(uint16_t h)
{
    const uint32_t sign = (h & 0x8000u) << 16, exp = (h >> 10) & 0x1f, man = h & 0x3ffu;
    uint32_t bits;
    if (exp == 0) {
        if (man == 0) {
            bits = sign;
        } else {   // subnormal: normalise
            int e = -1;
            uint32_t m = man;
            do {
                ++e;
                m <<= 1;
            } while (!(m & 0x400u));
            bits = sign | ((127 - 15 - e) << 23) | ((m & 0x3ffu) << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7f800000u | (man << 13);
    } else {
        bits = sign | ((exp + 127 - 15) << 23) | (man << 13);
    }
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

// A transfer buffer for one copy, released when the copy has been submitted
// (SDL keeps it alive until the GPU is done with it).
SDL_GPUTransferBuffer *transfer_buffer(Device &d, std::size_t bytes, bool upload)
{
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = upload ? SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD : SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = static_cast<Uint32>(bytes);
    SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(d.sdl(), &info);
    if (!t)
        fail("transfer buffer");
    return t;
}

}   // namespace

// --- Device -----------------------------------------------------------------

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

    for (Filter f : {Filter::Linear, Filter::Nearest}) {
        SDL_GPUSamplerCreateInfo s{};
        s.min_filter = s.mag_filter = f == Filter::Linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
        s.mipmap_mode = f == Filter::Linear ? SDL_GPU_SAMPLERMIPMAPMODE_LINEAR : SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        s.address_mode_u = s.address_mode_v = s.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        s.max_lod = 1000.0f;
        SDL_GPUSampler *sampler = SDL_CreateGPUSampler(d->device_, &s);
        if (!sampler)
            fail("sampler");
        (f == Filter::Linear ? d->linear_ : d->nearest_) = sampler;
    }
    return d;
}

Device::~Device()
{
    if (!device_)
        return;
    flush(true);
    SDL_ReleaseGPUSampler(device_, linear_);
    SDL_ReleaseGPUSampler(device_, nearest_);
    SDL_DestroyGPUDevice(device_);
}

SDL_GPUCommandBuffer *Device::commands()
{
    if (!commands_) {
        commands_ = SDL_AcquireGPUCommandBuffer(device_);
        if (!commands_)
            fail("command buffer");
    }
    return commands_;
}

void Device::flush(bool wait)
{
    if (!commands_)
        return;
    SDL_GPUCommandBuffer *cmd = commands_;
    commands_ = nullptr;
    pending_ = 0;
    if (!wait) {
        if (!SDL_SubmitGPUCommandBuffer(cmd))
            fail("submit");
        return;
    }
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (!fence)
        fail("submit");
    SDL_WaitForGPUFences(device_, true, &fence, 1);
    SDL_ReleaseGPUFence(device_, fence);
}

void Device::count_dispatch()
{
    if (++pending_ >= FLUSH_EVERY)
        flush(false);
}

// --- Cube -------------------------------------------------------------------

Cube::Cube(Device &device, int size, Format format, int levels)
    : device_(device), size_(size), levels_(levels), format_(format)
{
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_CUBE;
    info.format = sdl_format(format);
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    if (levels > 1)
        info.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;   // mip generation blits
    info.width = info.height = static_cast<Uint32>(size);
    info.layer_count_or_depth = CUBE_FACES;
    info.num_levels = static_cast<Uint32>(levels);
    texture_ = SDL_CreateGPUTexture(device_.sdl(), &info);
    if (!texture_)
        fail("cube texture");
}

Cube::~Cube()
{
    SDL_ReleaseGPUTexture(device_.sdl(), texture_);
}

int Cube::channels() const
{
    return format_ == Format::R32F || format_ == Format::R16F ? 1 : 4;
}

void Cube::generate_mips()
{
    if (levels_ > 1) {
        SDL_GenerateMipmapsForGPUTexture(device_.commands(), texture_);
        device_.count_dispatch();
    }
}

std::vector<float> Cube::read(int level) const
{
    const int s = std::max(1, size_ >> level);
    const std::size_t face_texels = static_cast<std::size_t>(s) * s;
    const std::size_t face_bytes = face_texels * texel_bytes(format_);
    SDL_GPUTransferBuffer *t = transfer_buffer(device_, face_bytes * CUBE_FACES, false);

    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(device_.commands());
    for (int f = 0; f < CUBE_FACES; ++f) {
        SDL_GPUTextureRegion region{};
        region.texture = texture_;
        region.mip_level = static_cast<Uint32>(level);
        region.layer = static_cast<Uint32>(f);
        region.w = region.h = static_cast<Uint32>(s);
        region.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = t;
        dst.offset = static_cast<Uint32>(face_bytes * f);
        SDL_DownloadFromGPUTexture(copy, &region, &dst);
    }
    SDL_EndGPUCopyPass(copy);
    device_.flush(true);

    const std::size_t values = face_texels * CUBE_FACES * channels();
    std::vector<float> out(values);
    const unsigned char *mapped = static_cast<const unsigned char *>(SDL_MapGPUTransferBuffer(device_.sdl(), t, false));
    if (!mapped)
        fail("map readback");
    switch (format_) {
    case Format::RGBA32F:
    case Format::R32F: std::memcpy(out.data(), mapped, values * 4); break;
    case Format::RGBA16F:
    case Format::R16F:
        for (std::size_t i = 0; i < values; ++i) {
            uint16_t h;
            std::memcpy(&h, mapped + 2 * i, 2);
            out[i] = half_to_float(h);
        }
        break;
    case Format::RGBA8:
        for (std::size_t i = 0; i < values; ++i)
            out[i] = mapped[i] / 255.0f;
        break;
    }
    SDL_UnmapGPUTransferBuffer(device_.sdl(), t);
    SDL_ReleaseGPUTransferBuffer(device_.sdl(), t);
    return out;
}

void Cube::write(const std::vector<float> &texels)
{
    if (format_ != Format::RGBA32F && format_ != Format::R32F)
        throw GpuError("Cube::write takes 32-bit float cubes only");
    const std::size_t face_bytes = static_cast<std::size_t>(size_) * size_ * texel_bytes(format_);
    if (texels.size() * 4 != face_bytes * CUBE_FACES)
        throw GpuError("Cube::write: wrong number of values");
    SDL_GPUTransferBuffer *t = transfer_buffer(device_, face_bytes * CUBE_FACES, true);
    void *mapped = SDL_MapGPUTransferBuffer(device_.sdl(), t, false);
    if (!mapped)
        fail("map upload");
    std::memcpy(mapped, texels.data(), face_bytes * CUBE_FACES);
    SDL_UnmapGPUTransferBuffer(device_.sdl(), t);

    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(device_.commands());
    for (int f = 0; f < CUBE_FACES; ++f) {
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = t;
        src.offset = static_cast<Uint32>(face_bytes * f);
        SDL_GPUTextureRegion region{};
        region.texture = texture_;
        region.layer = static_cast<Uint32>(f);
        region.w = region.h = static_cast<Uint32>(size_);
        region.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &region, false);
    }
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUTransferBuffer(device_.sdl(), t);
}

// --- Buffer -----------------------------------------------------------------

Buffer::Buffer(Device &device, std::size_t bytes) : device_(device), bytes_(bytes)
{
    SDL_GPUBufferCreateInfo info{};
    info.usage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
    info.size = static_cast<Uint32>(bytes);
    buffer_ = SDL_CreateGPUBuffer(device_.sdl(), &info);
    if (!buffer_)
        fail("storage buffer");
}

Buffer::~Buffer()
{
    if (upload_)
        SDL_ReleaseGPUTransferBuffer(device_.sdl(), upload_);
    SDL_ReleaseGPUBuffer(device_.sdl(), buffer_);
}

void Buffer::upload(const void *data, std::size_t bytes, std::size_t offset)
{
    if (offset + bytes > bytes_)
        throw GpuError("Buffer::upload past the end");
    // One transfer buffer the size of this buffer, kept: mapping it with
    // cycling gives a fresh one if the last upload is still in flight, so a
    // buffer uploaded every step (the flow's parameters) allocates nothing.
    if (!upload_)
        upload_ = transfer_buffer(device_, bytes_, true);
    void *mapped = SDL_MapGPUTransferBuffer(device_.sdl(), upload_, true);
    if (!mapped)
        fail("map upload");
    std::memcpy(mapped, data, bytes);
    SDL_UnmapGPUTransferBuffer(device_.sdl(), upload_);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(device_.commands());
    SDL_GPUTransferBufferLocation src{upload_, 0};
    SDL_GPUBufferRegion dst{buffer_, static_cast<Uint32>(offset), static_cast<Uint32>(bytes)};
    SDL_UploadToGPUBuffer(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
}

void Buffer::read(void *out, std::size_t bytes, std::size_t offset) const
{
    if (offset + bytes > bytes_)
        throw GpuError("Buffer::read past the end");
    SDL_GPUTransferBuffer *t = transfer_buffer(device_, bytes, false);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(device_.commands());
    SDL_GPUBufferRegion src{buffer_, static_cast<Uint32>(offset), static_cast<Uint32>(bytes)};
    SDL_GPUTransferBufferLocation dst{t, 0};
    SDL_DownloadFromGPUBuffer(copy, &src, &dst);
    SDL_EndGPUCopyPass(copy);
    device_.flush(true);
    void *mapped = SDL_MapGPUTransferBuffer(device_.sdl(), t, false);
    if (!mapped)
        fail("map readback");
    std::memcpy(out, mapped, bytes);
    SDL_UnmapGPUTransferBuffer(device_.sdl(), t);
    SDL_ReleaseGPUTransferBuffer(device_.sdl(), t);
}

// --- Kernel -----------------------------------------------------------------

Kernel::Kernel(Device &device, const char *shader, const Layout &layout)
    : device_(device), layout_(layout), name_(shader)
{
    ShaderCode code = embedded_shader(shader);
    if (!code.data)
        throw GpuError(std::string("no embedded shader named ") + shader);
    SDL_GPUComputePipelineCreateInfo info{};
    info.code = code.data;
    info.code_size = code.size;
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.num_samplers = static_cast<Uint32>(layout.sampled);
    info.num_readonly_storage_buffers = static_cast<Uint32>(layout.read_buffers);
    info.num_readwrite_storage_textures = static_cast<Uint32>(layout.written);
    info.num_readwrite_storage_buffers = static_cast<Uint32>(layout.buffers);
    info.num_uniform_buffers = static_cast<Uint32>(1 + layout.uniforms);
    info.threadcount_x = static_cast<Uint32>(layout.threads_x);
    info.threadcount_y = static_cast<Uint32>(layout.threads_y);
    info.threadcount_z = 1;
    pipeline_ = SDL_CreateGPUComputePipeline(device_.sdl(), &info);
    if (!pipeline_)
        fail("compute pipeline " + name_);
}

Kernel::~Kernel()
{
    SDL_ReleaseGPUComputePipeline(device_.sdl(), pipeline_);
}

void Kernel::dispatch(const Bindings &b, int face, int size, uint32_t count, uint32_t gx, uint32_t gy, uint32_t gz)
{
    if (static_cast<int>(b.sampled.size()) != layout_.sampled ||
        static_cast<int>(b.read_buffers.size()) != layout_.read_buffers ||
        static_cast<int>(b.written.size()) != layout_.written ||
        static_cast<int>(b.buffers.size()) != layout_.buffers ||
        static_cast<int>(b.uniforms.size()) != layout_.uniforms)
        throw GpuError("kernel " + name_ + " given bindings that do not match its layout");

    SDL_GPUCommandBuffer *cmd = device_.commands();
    std::vector<SDL_GPUStorageTextureReadWriteBinding> faces(b.written.size());
    for (std::size_t k = 0; k < b.written.size(); ++k) {
        faces[k] = {};
        faces[k].texture = b.written[k]->sdl();
        faces[k].layer = static_cast<Uint32>(face < 0 ? 0 : face);
    }
    std::vector<SDL_GPUStorageBufferReadWriteBinding> rw(b.buffers.size());
    for (std::size_t k = 0; k < b.buffers.size(); ++k) {
        rw[k] = {};
        rw[k].buffer = b.buffers[k]->sdl();
    }
    SDL_GPUComputePass *pass = SDL_BeginGPUComputePass(cmd, faces.data(), static_cast<Uint32>(faces.size()),
                                                       rw.data(), static_cast<Uint32>(rw.size()));
    SDL_BindGPUComputePipeline(pass, pipeline_);
    if (!b.sampled.empty()) {
        std::vector<SDL_GPUTextureSamplerBinding> s(b.sampled.size());
        for (std::size_t k = 0; k < s.size(); ++k)
            s[k] = {b.sampled[k].cube->sdl(), device_.sampler(b.sampled[k].filter)};
        SDL_BindGPUComputeSamplers(pass, 0, s.data(), static_cast<Uint32>(s.size()));
    }
    if (!b.read_buffers.empty()) {
        std::vector<SDL_GPUBuffer *> ro(b.read_buffers.size());
        for (std::size_t k = 0; k < ro.size(); ++k)
            ro[k] = b.read_buffers[k]->sdl();
        SDL_BindGPUComputeStorageBuffers(pass, 0, ro.data(), static_cast<Uint32>(ro.size()));
    }
    FaceUniforms fu{face, size, count, 0};
    SDL_PushGPUComputeUniformData(cmd, 0, &fu, sizeof fu);
    for (std::size_t k = 0; k < b.uniforms.size(); ++k) {
        if (b.uniforms[k].second > MAX_UNIFORM_BYTES)
            throw GpuError(name_ + ": uniform block " + std::to_string(k + 1) + " is larger than " +
                           std::to_string(MAX_UNIFORM_BYTES) + " bytes; use a storage buffer");
        SDL_PushGPUComputeUniformData(cmd, static_cast<Uint32>(k + 1), b.uniforms[k].first,
                                      static_cast<Uint32>(b.uniforms[k].second));
    }
    SDL_DispatchGPUCompute(pass, gx, gy, gz);
    SDL_EndGPUComputePass(pass);
    device_.count_dispatch();
}

void Kernel::run_faces(const Bindings &b, int size)
{
    if (size == 0) {
        if (b.written.empty())
            throw GpuError("kernel " + name_ + ": run_faces needs a size or a written cube");
        size = b.written[0]->size();
    }
    const uint32_t gx = static_cast<uint32_t>((size + layout_.threads_x - 1) / layout_.threads_x);
    const uint32_t gy = static_cast<uint32_t>((size + layout_.threads_y - 1) / layout_.threads_y);
    for (int f = 0; f < CUBE_FACES; ++f)
        dispatch(b, f, size, 0, gx, gy);
}

void Kernel::run_all_faces(const Bindings &b, int size)
{
    if (!b.written.empty())
        throw GpuError("kernel " + name_ + ": run_all_faces cannot write cube faces");
    const uint32_t gx = static_cast<uint32_t>((size + layout_.threads_x - 1) / layout_.threads_x);
    const uint32_t gy = static_cast<uint32_t>((size + layout_.threads_y - 1) / layout_.threads_y);
    dispatch(b, -1, size, 0, gx, gy, CUBE_FACES);
}

void Kernel::run_items(const Bindings &b, std::size_t n)
{
    if (!b.written.empty())
        throw GpuError("kernel " + name_ + ": run_items cannot write cube faces");
    const uint32_t gx = static_cast<uint32_t>((n + layout_.threads_x - 1) / layout_.threads_x);
    dispatch(b, -1, 0, static_cast<uint32_t>(n), gx, 1);
}

}   // namespace ecumene
