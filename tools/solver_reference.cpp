// Writes tests/data/solver_reference.bin from fluid_advect itself: its Planet
// with the barotropic solver (tests/surface_configs.inc, solver_config), run
// for SOLVER_CALLS calls of ADVECT_SUBSTEPS. Ecumene's tests/test_solver.cpp
// compares where the particles went. Built and run as tools/advect_reference.cpp
// is (replace its name).
//
// File: int32 counts (particles, calls), then the particles (12 floats each)
// after the run.

#include <SDL.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#include "planet.hpp"
#include "surface_configs.inc"
#include "fluid_advect_patch.hpp"

namespace fs = std::filesystem;

int main(int argc, char **argv)
{
    if (argc != 2) { std::fprintf(stderr, "usage: solver_reference OUT.bin\n"); return 2; }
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

    PlanetParams pp;
    solver_config(pp);
    pp.faceRes = 16;
    pp.supersample = 1;
    Planet planet(pp);
    for (int k = 0; k < SOLVER_CALLS; ++k) {
        planet.step(ADVECT_SUBSTEPS);
        glFinish();
    }
    FILE *out = std::fopen(argv[1], "wb");
    int32_t header[2] = {SURFACE_PARTICLES, SOLVER_CALLS};
    std::fwrite(header, sizeof header, 1, out);
    std::vector<float> data(size_t(SURFACE_PARTICLES) * 12);
    glGetNamedBufferSubData(planet.particleBuffer(), 0, GLsizeiptr(data.size() * 4), data.data());
    std::fwrite(data.data(), 4, data.size(), out);
    std::fclose(out);
    return 0;
}
