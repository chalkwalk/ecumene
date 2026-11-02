// Writes tests/data/flow_reference.bin from fluid_advect itself: its FlowModel
// (CPU) and its flow.glsl run through OpenGL, as fluid_advect runs it. Ecumene's
// tests/test_flow.cpp checks the lifted flow against this file.
//
// Build and run (needs fluid_advect's tree and its dependencies: SDL2, epoxy, libpng):
//   FA=/home/programming/fluid_advect
//   g++ -O2 -std=c++17 -I$FA/src -Itests tools/flow_reference.cpp $FA/src/flow_model.cpp \
//       $FA/src/gl_util.cpp $(pkg-config --cflags --libs sdl2 epoxy) \
//       -DFA_SHADERS="\"$FA/shaders\"" -DFA_SHADER_DIR="\"$FA/shaders\"" -o build/flow_reference
//   build/flow_reference tests/data/flow_reference.bin
//
// File: for each config, the jet table (kLutSize * 8 floats), the palette table
// (kLutSize * 24), the packed FlowUBO (bytes), then per point the stream
// function's gradient and value and the velocity (8 floats). Preceded by the
// counts as int32: configs, lut size, ubo bytes, points.

#include <SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "flow_model.hpp"
#include "gl_util.hpp"
#include "flow_configs.inc"

static std::string read_file(const std::string &path)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) { std::fprintf(stderr, "cannot read %s\n", path.c_str()); std::exit(1); }
    std::string s;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    std::fclose(f);
    return s;
}

int main(int argc, char **argv)
{
    if (argc != 2) { std::fprintf(stderr, "usage: flow_reference OUT.bin\n"); return 2; }
    SDL_Init(SDL_INIT_VIDEO);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window *win = SDL_CreateWindow("ref", 0, 0, 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!win || !SDL_GL_CreateContext(win)) { std::fprintf(stderr, "GL: %s\n", SDL_GetError()); return 1; }
    std::fprintf(stderr, "GL: %s\n", (const char *)glGetString(GL_RENDERER));

    const std::string dir = FA_SHADERS;
    // Two lines differ on purpose. The first: fluid_advect's belt eddies take a cell index
    // mod n with % on negative numbers, which GLSL leaves undefined (Mesa's GL
    // and SPIR-V disagree). Ecumene's flow.glsl uses a defined form; the
    // reference uses it too, so the rest can be compared exactly.
    std::string flow = read_file(dir + "/flow.glsl");
    const std::string old_mod = "uint iw = uint(((i % n) + n) % n);";
    const std::size_t at = flow.find(old_mod);
    if (at == std::string::npos) { std::fprintf(stderr, "flow.glsl: the cell index line has changed\n"); return 1; }
    flow.replace(at, old_mod.size(), "uint iw = uint(i + 4096 * n) % uint(n);");
    // And latitude: Ecumene takes it from atan, since drivers' asin is coarse
    // (see shaders/flow.glsl); the reference does the same, so both read the
    // same latitudes (atan agrees bit for bit between Mesa's OpenGL and Vulkan).
    const std::string old_lat = "float lat = asin(y);";
    const std::size_t at_lat = flow.find(old_lat);
    if (at_lat == std::string::npos) { std::fprintf(stderr, "flow.glsl: the latitude line has changed\n"); return 1; }
    flow.replace(at_lat, old_lat.size(), "float lat = atan(y, sqrt(max(1.0 - y * y, 0.0)));");
    std::string src = "#version 430\n" + read_file(dir + "/common.glsl") + flow + R"(
layout(local_size_x = 64) in;
layout(std430, binding = 5) readonly buffer Q { vec4 q[]; };
layout(std430, binding = 6) writeonly buffer R { vec4 r[]; };
uniform int uN;
void main() {
  int i = int(gl_GlobalInvocationID.x);
  if (i >= uN) return;
  vec3 p = normalize(q[i].xyz);
  r[2 * i] = psiGrad(p, uMask, -1);
  r[2 * i + 1] = vec4(velocity(p), 0.0);
}
)";
    GLuint sh = glCreateShader(GL_COMPUTE_SHADER);
    const char *s = src.c_str();
    glShaderSource(sh, 1, &s, nullptr);
    glCompileShader(sh);
    GLint ok;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[8192]; glGetShaderInfoLog(sh, sizeof log, nullptr, log); std::fprintf(stderr, "%s\n", log); return 1; }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, sh);
    glLinkProgram(prog);

    FILE *out = std::fopen(argv[1], "wb");
    int32_t header[4] = {FLOW_CONFIGS, kLutSize, int32_t(sizeof(FlowUBO)), FLOW_POINTS};
    std::fwrite(header, sizeof header, 1, out);

    std::vector<float> pts(size_t(FLOW_POINTS) * 4, 0.0f);
    for (int i = 0; i < FLOW_POINTS; ++i) flow_point(i, &pts[size_t(i) * 4]);

    GLuint solver;  // the solver is off; bind an empty cube for completeness
    glGenTextures(1, &solver);
    glBindTexture(GL_TEXTURE_CUBE_MAP, solver);
    for (int f = 0; f < 6; ++f)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA32F, 1, 1, 0, GL_RGBA, GL_FLOAT, nullptr);

    for (int c = 0; c < FLOW_CONFIGS; ++c) {
        FlowParams p;
        flow_config(p, c);
        FlowModel m;
        m.init(p);
        for (int k = 0; k < FLOW_STEPS; ++k) m.advance(FLOW_DT);
        FlowUBO ubo;
        m.pack(ubo);
        std::fwrite(m.jetTable().data(), 4, m.jetTable().size(), out);
        std::fwrite(m.paletteTable().data(), 4, m.paletteTable().size(), out);
        std::fwrite(&ubo, sizeof ubo, 1, out);

        GLuint bufs[5];
        glGenBuffers(5, bufs);
        glBindBufferBase(GL_UNIFORM_BUFFER, 0, bufs[0]);
        glBufferData(GL_UNIFORM_BUFFER, sizeof ubo, &ubo, GL_STATIC_DRAW);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, bufs[1]);
        glBufferData(GL_SHADER_STORAGE_BUFFER, m.jetTable().size() * 4, m.jetTable().data(), GL_STATIC_DRAW);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, bufs[2]);
        glBufferData(GL_SHADER_STORAGE_BUFFER, m.paletteTable().size() * 4, m.paletteTable().data(), GL_STATIC_DRAW);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, bufs[3]);
        glBufferData(GL_SHADER_STORAGE_BUFFER, pts.size() * 4, pts.data(), GL_STATIC_DRAW);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, bufs[4]);
        glBufferData(GL_SHADER_STORAGE_BUFFER, size_t(FLOW_POINTS) * 32, nullptr, GL_STATIC_READ);
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_CUBE_MAP, solver);
        glUseProgram(prog);
        glUniform1i(glGetUniformLocation(prog, "uN"), FLOW_POINTS);
        glUniform1i(glGetUniformLocation(prog, "uSolverTex"), 7);
        glDispatchCompute((FLOW_POINTS + 63) / 64, 1, 1);
        glMemoryBarrier(GL_ALL_BARRIER_BITS);
        std::vector<float> r(size_t(FLOW_POINTS) * 8);
        glGetNamedBufferSubData(bufs[4], 0, r.size() * 4, r.data());
        std::fwrite(r.data(), 4, r.size(), out);
        glDeleteBuffers(5, bufs);
        std::fprintf(stderr, "config %d: %zu vortices\n", c, m.vortices().size());
    }
    std::fclose(out);
    return 0;
}
