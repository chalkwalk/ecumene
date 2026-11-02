// Writes tests/data/surface_reference.bin from fluid_advect itself: its Planet
// builds the Voronoi surface from its particles, which then read it back as
// they move on (tests/surface_configs.inc). Ecumene's tests/test_surface.cpp
// compares. Built and run as tools/advect_reference.cpp is (replace its name).
//
// File: int32 counts (configs, particles, face size of the Voronoi grid), then
// for each config: the colour cube (plain cube map faces +X..-Z, rows from the
// top, RGBA8) after the first ADVECT_CALLS, and the particles (12 floats each)
// after the rest.

#include <SDL.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "planet.hpp"
#include "surface_configs.inc"
#include "fluid_advect_patch.hpp"

namespace fs = std::filesystem;

int main(int argc, char **argv)
{
    if (argc != 2) { std::fprintf(stderr, "usage: surface_reference OUT.bin\n"); return 2; }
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

    const int N = SURFACE_FACE * SURFACE_SUPERSAMPLE;
    FILE *out = std::fopen(argv[1], "wb");
    int32_t header[3] = {SURFACE_CONFIGS, SURFACE_PARTICLES, N};
    std::fwrite(header, sizeof header, 1, out);
    for (int c = 0; c < SURFACE_CONFIGS; ++c) {
        PlanetParams pp;
        surface_config(pp, c);
        pp.blur = 0;   // the band limit comes later: compare the Voronoi itself
        pp.veil = 0;
        Planet planet(pp);
        for (int k = 0; k < ADVECT_CALLS; ++k) {
            planet.step(ADVECT_SUBSTEPS);
            glFinish();
        }
        planet.buildSurface();
        glFinish();
        std::vector<uint8_t> cube(size_t(6) * N * N * 4);
        glGetTextureImage(planet.surfaceTex(), 0, GL_RGBA, GL_UNSIGNED_BYTE, GLsizei(cube.size()), cube.data());
        std::fwrite(cube.data(), 1, cube.size(), out);
        for (int k = 0; k < ADVECT_CALLS; ++k) {
            planet.buildSurface();
            planet.step(ADVECT_SUBSTEPS);
            glFinish();
        }
        std::vector<float> data(size_t(SURFACE_PARTICLES) * 12);
        glGetNamedBufferSubData(planet.particleBuffer(), 0, GLsizeiptr(data.size() * 4), data.data());
        std::fwrite(data.data(), 4, data.size(), out);
        std::fprintf(stderr, "config %d done\n", c);
    }
    std::fclose(out);
    return 0;
}
