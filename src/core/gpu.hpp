// The GPU layer (DESIGN.md §2): the little of SDL3's GPU API the layers use,
// so no layer calls SDL directly. A device, cube-face images, compute kernels
// run once per face, and reading results back.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

struct SDL_GPUDevice;
struct SDL_GPUTexture;
struct SDL_GPUComputePipeline;

namespace ecumene {

struct ShaderCode {
    const unsigned char *data;
    std::size_t size;
};

// SPIR-V compiled from shaders/NAME.comp and embedded at build time; data is
// null if there is no such shader.
ShaderCode embedded_shader(const char *name);

class GpuError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

class Device {
  public:
    // A device with no window, for bakes and tests. `driver` is SDL's name for
    // the backend ("vulkan"), or empty for SDL's choice.
    static std::unique_ptr<Device> create_headless(const std::string &driver = {});
    ~Device();
    Device(const Device &) = delete;
    Device &operator=(const Device &) = delete;

    SDL_GPUDevice *sdl() const { return device_; }
    const std::string &driver() const { return driver_; }
    const std::string &name() const { return name_; }   // the GPU, as the driver names it

  private:
    Device() = default;
    SDL_GPUDevice *device_ = nullptr;
    std::string driver_, name_;
};

// Six faces of size x size texels, four 32-bit floats a texel, that kernels
// write and read.
class FaceImage {
  public:
    FaceImage(Device &device, int size);
    ~FaceImage();
    FaceImage(const FaceImage &) = delete;
    FaceImage &operator=(const FaceImage &) = delete;

    int size() const { return size_; }
    SDL_GPUTexture *sdl() const { return texture_; }

    // Every texel, face by face, row by row from the top: 6 * size * size * 4
    // floats.
    std::vector<float> read() const;

  private:
    Device &device_;
    SDL_GPUTexture *texture_ = nullptr;
    int size_;
};

// A compute kernel that writes FaceImages, one dispatch per face.
//
// The shader follows SDL's SPIR-V layout: images it writes are
// `layout(set = 1, binding = k, rgba32f) uniform image2D` in the order passed
// to run(), and two uniform blocks in set 2: binding 0 is the face
// (`int face; int size;`), binding 1 the kernel's own parameters, if any.
class FaceKernel {
  public:
    FaceKernel(Device &device, const char *shader, int num_outputs, int threads = 8);
    ~FaceKernel();
    FaceKernel(const FaceKernel &) = delete;
    FaceKernel &operator=(const FaceKernel &) = delete;

    // Runs over every face of `outputs` (all the same size), with `params`
    // (std140) as the second uniform block.
    void run(const std::vector<FaceImage *> &outputs, const void *params = nullptr,
             std::size_t params_size = 0);

  private:
    Device &device_;
    SDL_GPUComputePipeline *pipeline_ = nullptr;
    int num_outputs_, threads_;
};

}   // namespace ecumene
