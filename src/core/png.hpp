// PNG output, 8 or 16 bits a channel. Ecumene's own writer, with miniz (from
// tinyexr) for compression: stb_image_write has no 16-bit PNG, which height needs.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ecumene {

// `channels` is 1 (grey), 3 (RGB) or 4 (RGBA); rows from the top.
void write_png8(const std::string &path, int width, int height, int channels, const std::vector<uint8_t> &pixels);
void write_png16(const std::string &path, int width, int height, int channels, const std::vector<uint16_t> &pixels);

// The same file, in memory.
std::vector<uint8_t> encode_png8(int width, int height, int channels, const std::vector<uint8_t> &pixels);

// A unit normal as 8-bit RGB, n * 0.5 + 0.5. A step of 8 bits is 0.45 degrees,
// steeper than most of a gentle world, so what lies between two steps is spread
// over neighbouring texels (`x`, `y`: this one's place) and their mean is right.
// Level ground stays level: a still sea has no grain.
void normal_bytes(const double *n, int x, int y, uint8_t *rgb);

}   // namespace ecumene
