// The two lines of fluid_advect's shaders that Ecumene changes on purpose
// (shaders/flow.glsl says why), applied to fluid_advect's sources so the
// reference tools compare everything else exactly:
//  - latitude from atan, not asin: asin is redefined at the end of common.glsl,
//    which every fluid_advect shader includes first;
//  - the belt eddies' cell index without % on negative numbers.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>

inline std::string read_text(const std::string &path)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) {
        std::fprintf(stderr, "cannot read %s\n", path.c_str());
        std::exit(1);
    }
    std::string s;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        s.append(buf, n);
    std::fclose(f);
    return s;
}

// `name` is the file's name in fluid_advect's shaders/; returns `text` patched.
inline std::string patch_fluid_advect_shader(const std::string &name, std::string text)
{
    auto replace = [&](const std::string &from, const std::string &to) {
        const std::size_t at = text.find(from);
        if (at == std::string::npos) {
            std::fprintf(stderr, "%s: \"%s\" not found; fluid_advect has changed\n", name.c_str(), from.c_str());
            std::exit(1);
        }
        text.replace(at, from.size(), to);
    };
    if (name == "common.glsl")
        text += "\n#define asin(x) atan((x), sqrt(max(1.0 - (x) * (x), 0.0)))\n";
    if (name == "flow.glsl")
        replace("uint iw = uint(((i % n) + n) % n);", "uint iw = uint(i + 4096 * n) % uint(n);");
    return text;
}
