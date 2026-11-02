// The GPU layer (DESIGN.md §2): the little of SDL3's GPU API the layers use,
// so no layer calls SDL directly.
//
// - Cube: a cube texture, written by kernels one face at a time and read
//   through a sampler as a samplerCube. Ecumene's cubes hold equi-angular
//   faces; shaders/cube.glsl's cube_sampler_dir() turns a direction into the
//   one a hardware cube sampler needs to find it (filtering seamlessly across
//   edges, since the warp keeps them in place).
// - Buffer: a storage buffer. Integer grids over the sphere (particle ids, the
//   Voronoi flood) are buffers indexed (face * size + row) * size + column,
//   because a kernel may write any face, and SDL binds a writable texture one
//   face at a time.
// - Kernel: a compute shader, dispatched over every face of a cube or over a
//   1D range, with resources in SDL's SPIR-V binding order:
//     set 0: sampled cubes, then read-only storage buffers
//     set 1: written cube faces (image2D), then read-write storage buffers
//     set 2: uniform blocks; binding 0 is always `int face; int size;`
//   A uniform block holds at most MAX_UNIFORM_BYTES (SDL's limit for a push);
//   larger parameter blocks go in read-only storage buffers.
// Work is recorded into one command buffer and submitted by flush(), by any
// read, or every few hundred dispatches (a single submission of thousands has
// run past the driver's GPU timeout before).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

struct SDL_GPUDevice;
struct SDL_GPUTexture;
struct SDL_GPUBuffer;
struct SDL_GPUSampler;
struct SDL_GPUComputePipeline;
struct SDL_GPUCommandBuffer;
struct SDL_GPUTransferBuffer;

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

constexpr std::size_t MAX_UNIFORM_BYTES = 4096;

enum class Filter { Nearest, Linear };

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
    const std::string &name() const { return name_; }

    // The command buffer work is being recorded into.
    SDL_GPUCommandBuffer *commands();
    // Submits what has been recorded; with `wait`, until the GPU has done it.
    void flush(bool wait = false);
    void count_dispatch();
    SDL_GPUSampler *sampler(Filter f) const { return f == Filter::Linear ? linear_ : nearest_; }

  private:
    Device() = default;
    SDL_GPUDevice *device_ = nullptr;
    SDL_GPUCommandBuffer *commands_ = nullptr;
    SDL_GPUSampler *linear_ = nullptr, *nearest_ = nullptr;
    int pending_ = 0;
    std::string driver_, name_;
};

enum class Format { RGBA32F, RGBA16F, RGBA8, R32F, R16F };

// Six faces of size x size texels, with `levels` mip levels.
class Cube {
  public:
    Cube(Device &device, int size, Format format, int levels = 1);
    ~Cube();
    Cube(const Cube &) = delete;
    Cube &operator=(const Cube &) = delete;

    int size() const { return size_; }
    int levels() const { return levels_; }
    Format format() const { return format_; }
    SDL_GPUTexture *sdl() const { return texture_; }

    // Fills the smaller mip levels from level 0.
    void generate_mips();
    // Every texel of a level as floats, all channels of the format, face by
    // face, rows from the top. RGBA8 is returned in [0, 1].
    std::vector<float> read(int level = 0) const;
    // Replaces level 0 with `texels` (the layout read() returns). RGBA32F and
    // R32F only.
    void write(const std::vector<float> &texels);
    int channels() const;

  private:
    Device &device_;
    SDL_GPUTexture *texture_ = nullptr;
    int size_, levels_;
    Format format_;
};

class Buffer {
  public:
    Buffer(Device &device, std::size_t bytes);
    ~Buffer();
    Buffer(const Buffer &) = delete;
    Buffer &operator=(const Buffer &) = delete;

    std::size_t bytes() const { return bytes_; }
    SDL_GPUBuffer *sdl() const { return buffer_; }

    void upload(const void *data, std::size_t bytes, std::size_t offset = 0);
    template <class T> void upload(const std::vector<T> &v) { upload(v.data(), v.size() * sizeof(T)); }
    void read(void *out, std::size_t bytes, std::size_t offset = 0) const;
    template <class T> std::vector<T> read() const
    {
        std::vector<T> v(bytes_ / sizeof(T));
        read(v.data(), v.size() * sizeof(T));
        return v;
    }

  private:
    Device &device_;
    SDL_GPUBuffer *buffer_ = nullptr;
    SDL_GPUTransferBuffer *upload_ = nullptr;   // kept, and cycled, for repeated uploads
    std::size_t bytes_;
};

// What a dispatch reads and writes, in binding order within each kind.
struct Bindings {
    struct Sampled {
        const Cube *cube;
        Filter filter;
    };
    std::vector<Sampled> sampled;             // set 0, samplerCube
    std::vector<const Buffer *> read_buffers; // set 0, after the samplers
    std::vector<Cube *> written;              // set 1, image2D: the face being dispatched, level 0
    std::vector<Buffer *> buffers;            // set 1, after the written faces
    std::vector<std::pair<const void *, std::size_t>> uniforms;   // set 2, from binding 1 (std140), each at most MAX_UNIFORM_BYTES
};

class Kernel {
  public:
    // The counts must match the shader's declarations. `threads` is the
    // workgroup's local size: x by y for face kernels, x for 1D kernels.
    struct Layout {
        int sampled = 0, read_buffers = 0, written = 0, buffers = 0, uniforms = 0;
        int threads_x = 8, threads_y = 8;
    };
    Kernel(Device &device, const char *shader, const Layout &layout);
    ~Kernel();
    Kernel(const Kernel &) = delete;
    Kernel &operator=(const Kernel &) = delete;

    // One dispatch per face, over size x size texels; `written` cubes are bound
    // at that face. `size` defaults to the first written cube's.
    void run_faces(const Bindings &b, int size = 0);
    // One dispatch over all six faces, size x size texels each, for kernels
    // that write only buffers: the face is gl_WorkGroupID.z (the Dispatch
    // block's `face` is -1). Six times fewer dispatches than run_faces.
    void run_all_faces(const Bindings &b, int size);
    // One dispatch over n items (gl_GlobalInvocationID.x; the uniform `count`
    // is n, for the shader's bounds check); no written cubes.
    void run_items(const Bindings &b, std::size_t n);

  private:
    void dispatch(const Bindings &b, int face, int size, uint32_t count, uint32_t gx, uint32_t gy, uint32_t gz = 1);
    Device &device_;
    SDL_GPUComputePipeline *pipeline_ = nullptr;
    Layout layout_;
    std::string name_;
};

}   // namespace ecumene
