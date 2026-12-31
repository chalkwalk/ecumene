// Writes tests/data/advect_reference.bin from fluid_advect itself: its Planet
// (src/planet.*) seeds particles and steps them with its advect.comp under
// OpenGL, on a copy of its shaders with the two lines Ecumene changes
// (tools/fluid_advect_patch.hpp). Ecumene's tests/test_advect.cpp checks the
// lifted particles against this file.
//
// Build and run (needs fluid_advect's tree and its dependencies: SDL2, epoxy, libpng):
//   FA=PATH/TO/fluid_advect   (Ecumene's predecessor, not published)
//   g++ -O2 -std=c++17 -I$FA/src -Itests -Itools tools/advect_reference.cpp $FA/src/planet.cpp \
//       $FA/src/flow_model.cpp $FA/src/solver.cpp $FA/src/image_io.cpp $FA/src/gl_util.cpp \
//       $(pkg-config --cflags --libs sdl2 epoxy libpng) -DFA_SHADERS="\"$FA/shaders\"" \
//       -DFA_SHADER_DIR="\"$PWD/build/fa_shaders\"" -o build/advect_reference
//   build/advect_reference tests/data/advect_reference.bin
// (FA_SHADER_DIR is where fluid_advect's gl_util.cpp loads shaders from: the
// patched copy, which this tool writes before it starts.) On llvmpipe, which
// offers GLSL 4.50 and fluid_advect asks for 4.60, run it with
// LIBGL_ALWAYS_SOFTWARE=1 MESA_GL_VERSION_OVERRIDE=4.6 MESA_GLSL_VERSION_OVERRIDE=460;
// comparing the two drivers' files is how test_advect's bounds were set.
//
// File: int32 counts (configs, particles, calls, ubo bytes), then for each
// config: the particles as seeded and after each step() call (12 floats each),
// and the packed FlowUBO after the last.

#include <SDL.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "planet.hpp"
#include "advect_configs.inc"
#include "fluid_advect_patch.hpp"

namespace fs = std::filesystem;

int main(int argc, char **argv)
{
    if (argc != 2) { std::fprintf(stderr, "usage: advect_reference OUT.bin\n"); return 2; }
    fs::create_directories(FA_SHADER_DIR);
    for (const auto &e : fs::directory_iterator(FA_SHADERS)) {
        const std::string name = e.path().filename().string();
        std::ofstream(fs::path(FA_SHADER_DIR) / name, std::ios::binary)
            << patch_fluid_advect_shader(name, read_text(e.path().string()));
    }

    SDL_Init(SDL_INIT_VIDEO);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 5);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window *win = SDL_CreateWindow("ref", 0, 0, 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!win || !SDL_GL_CreateContext(win)) { std::fprintf(stderr, "GL: %s\n", SDL_GetError()); return 1; }
    std::fprintf(stderr, "GL: %s\n", (const char *)glGetString(GL_RENDERER));

    FILE *out = std::fopen(argv[1], "wb");
    int32_t header[4] = {ADVECT_CONFIGS, ADVECT_PARTICLES, ADVECT_CALLS, int32_t(sizeof(FlowUBO))};
    std::fwrite(header, sizeof header, 1, out);
    for (int c = 0; c < ADVECT_CONFIGS; ++c) {
        PlanetParams pp;
        advect_config(pp, c);
        pp.faceRes = 16;   // the surface is not built here; keep its textures small
        pp.supersample = 1;
        Planet planet(pp);
        std::vector<float> data(size_t(ADVECT_PARTICLES) * 12);
        auto dump = [&] {
            glFinish();
            glGetNamedBufferSubData(planet.particleBuffer(), 0, GLsizeiptr(data.size() * 4), data.data());
            std::fwrite(data.data(), 4, data.size(), out);
        };
        dump();
        for (int k = 0; k < ADVECT_CALLS; ++k) {
            planet.step(ADVECT_SUBSTEPS);
            glFinish();   // so the vortex velocities requested at the end are always ready for the next step
            dump();
        }
        FlowUBO ubo;
        std::memset(&ubo, 0, sizeof ubo);
        planet.flow().pack(ubo);
        std::fwrite(&ubo, sizeof ubo, 1, out);
        std::fprintf(stderr, "config %d: %zu vortices, time %.3f\n", c, planet.flow().vortices().size(), planet.flow().time());
    }
    std::fclose(out);
    return 0;
}
