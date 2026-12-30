#include "core/png.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

#include "miniz.h"

namespace ecumene {

namespace {

void put32(std::vector<uint8_t> &out, uint32_t v)
{
    for (int s = 24; s >= 0; s -= 8)
        out.push_back(static_cast<uint8_t>(v >> s));
}

void chunk(std::vector<uint8_t> &out, const char type[4], const std::vector<uint8_t> &data)
{
    put32(out, static_cast<uint32_t>(data.size()));
    std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    mz_ulong crc = mz_crc32(MZ_CRC32_INIT, out.data() + start, out.size() - start);
    put32(out, static_cast<uint32_t>(crc));
}

// `raw` is the image as PNG scanlines without filter bytes: big-endian samples.
std::vector<uint8_t> encode(int width, int height, int channels, int depth, const uint8_t *raw)
{
    if (channels != 1 && channels != 3 && channels != 4)
        throw std::invalid_argument("PNG: 1, 3 or 4 channels");
    const std::size_t row = static_cast<std::size_t>(width) * channels * (depth / 8);

    // Each row as its difference from its neighbours, by whichever of PNG's
    // filters leaves the smallest numbers (the specification's own advice).
    const std::size_t step = static_cast<std::size_t>(channels) * (depth / 8);
    std::vector<uint8_t> filtered, best(row), tried(row);
    filtered.reserve((row + 1) * height);
    for (int y = 0; y < height; ++y) {
        const uint8_t *at = raw + y * row, *up = y ? at - row : nullptr;
        long least = -1;
        uint8_t kind = 0;
        for (int f = 0; f < 5; ++f) {
            if (depth == 16 && f != 0 && f != 2)
                continue;   // tools/globe.py reads these itself (Pillow drops half of 16 bits), and knows only the two
            long sum = 0;
            for (std::size_t i = 0; i < row; ++i) {
                const int a = i >= step ? at[i - step] : 0, b = up ? up[i] : 0, c = up && i >= step ? up[i - step] : 0;
                int guess = 0;
                if (f == 1)
                    guess = a;
                else if (f == 2)
                    guess = b;
                else if (f == 3)
                    guess = (a + b) / 2;
                else if (f == 4) {
                    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                    guess = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
                }
                tried[i] = static_cast<uint8_t>(at[i] - guess);
                sum += std::abs(static_cast<int8_t>(tried[i]));
            }
            if (least < 0 || sum < least)
                least = sum, kind = static_cast<uint8_t>(f), best.swap(tried);
        }
        filtered.push_back(kind);
        filtered.insert(filtered.end(), best.begin(), best.end());
    }
    mz_ulong packed_size = mz_compressBound(static_cast<mz_ulong>(filtered.size()));
    std::vector<uint8_t> packed(packed_size);
    if (mz_compress2(packed.data(), &packed_size, filtered.data(), static_cast<mz_ulong>(filtered.size()), 6) != MZ_OK)
        throw std::runtime_error("PNG: compression failed");
    packed.resize(packed_size);

    std::vector<uint8_t> header;
    put32(header, static_cast<uint32_t>(width));
    put32(header, static_cast<uint32_t>(height));
    header.push_back(static_cast<uint8_t>(depth));
    header.push_back(channels == 1 ? 0 : channels == 3 ? 2 : 6);
    header.insert(header.end(), {0, 0, 0});   // deflate, adaptive filtering, no interlace

    std::vector<uint8_t> file = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    chunk(file, "IHDR", header);
    chunk(file, "IDAT", packed);
    chunk(file, "IEND", {});
    return file;
}

void write(const std::string &path, int width, int height, int channels, int depth, const uint8_t *raw)
{
    const std::vector<uint8_t> file = encode(width, height, channels, depth, raw);

    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(file.data()), static_cast<std::streamsize>(file.size()));
    if (!out)
        throw std::runtime_error("cannot write " + path);
}

void check_size(std::size_t have, int width, int height, int channels)
{
    if (have != static_cast<std::size_t>(width) * height * channels)
        throw std::invalid_argument("PNG: pixel count does not match the size");
}

}   // namespace

void write_png8(const std::string &path, int width, int height, int channels, const std::vector<uint8_t> &pixels)
{
    check_size(pixels.size(), width, height, channels);
    write(path, width, height, channels, 8, pixels.data());
}

std::vector<uint8_t> encode_png8(int width, int height, int channels, const std::vector<uint8_t> &pixels)
{
    check_size(pixels.size(), width, height, channels);
    return encode(width, height, channels, 8, pixels.data());
}

void write_png16(const std::string &path, int width, int height, int channels, const std::vector<uint16_t> &pixels)
{
    check_size(pixels.size(), width, height, channels);
    std::vector<uint8_t> be(pixels.size() * 2);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        be[2 * i] = static_cast<uint8_t>(pixels[i] >> 8);
        be[2 * i + 1] = static_cast<uint8_t>(pixels[i] & 0xff);
    }
    write(path, width, height, channels, 16, be.data());
}

void normal_bytes(const double *n, int x, int y, uint8_t *rgb)
{
    const bool level = std::abs(n[0]) < 1e-5 && std::abs(n[1]) < 1e-5;
    for (int c = 0; c < 3; c++) {
        // Interleaved gradient noise (Jimenez 2014): any few neighbours cover 0 to 1 evenly.
        const double at = 0.06711056 * (x + 47.0 * c) + 0.00583715 * (y + 17.0 * c), wave = 52.9829189 * (at - std::floor(at));
        const double within = level || c == 2 ? 0.5 : wave - std::floor(wave);
        rgb[c] = uint8_t(std::clamp(std::floor((n[c] * 0.5 + 0.5) * 255 + within), 0.0, 255.0));
    }
}

}   // namespace ecumene
