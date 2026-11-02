// Writes tests/data/finish_reference.bin from fluid_advect itself: its Planet
// builds the surface and then the finished maps (blur, veil, relief, normals)
// for tests/surface_configs.inc's finish_config. Ecumene's tests/test_finish.cpp
// compares. Built and run as tools/advect_reference.cpp is (replace its name).
// It reads Planet's textures directly, so it opens the class up: a reference
// tool only.
//
// File: int32 counts (configs, face size), then for each config, faces +X..-Z
// with rows from the top (plain cube maps): the final colour (RGBA8), the
// relief in km, the normals (object space, n * 0.5 + 0.5, and in w the
// cavity term with cast shadows off; 4 values), both as half floats, which
// is how fluid_advect keeps them.

#include <SDL.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#define private public
#include "planet.hpp"
#undef private
#include "surface_configs.inc"
#include "fluid_advect_patch.hpp"

namespace fs = std::filesystem;

int main(int argc, char **argv)
{
    if (argc != 2) { std::fprintf(stderr, "usage: finish_reference OUT.bin\n"); return 2; }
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
    int32_t header[2] = {SURFACE_CONFIGS, N};
    std::fwrite(header, sizeof header, 1, out);
    for (int c = 0; c < SURFACE_CONFIGS; ++c) {
        PlanetParams pp;
        finish_config(pp, c);
        pp.shadows = false;   // Ecumene leaves cast shadows to the renderer
        Planet planet(pp);
        for (int k = 0; k < ADVECT_CALLS; ++k) {
            planet.step(ADVECT_SUBSTEPS);
            glFinish();
        }
        planet.buildSurface();
        glFinish();
        std::vector<uint8_t> colour(size_t(6) * N * N * 4);
        glGetTextureImage(planet.finalTex_, 0, GL_RGBA, GL_UNSIGNED_BYTE, GLsizei(colour.size()), colour.data());
        std::fwrite(colour.data(), 1, colour.size(), out);
        std::vector<uint16_t> relief(size_t(6) * N * N);
        glGetTextureImage(planet.reliefTex_, 0, GL_RED, GL_HALF_FLOAT, GLsizei(relief.size() * 2), relief.data());
        std::fwrite(relief.data(), 2, relief.size(), out);
        std::vector<uint16_t> normal(size_t(6) * N * N * 4);
        glGetTextureImage(planet.normalTex_, 0, GL_RGBA, GL_HALF_FLOAT, GLsizei(normal.size() * 2), normal.data());
        std::fwrite(normal.data(), 2, normal.size(), out);
        std::fprintf(stderr, "config %d done\n", c);
    }
    std::fclose(out);
    return 0;
}
