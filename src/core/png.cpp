#include "core/png.hpp"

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
void write(const std::string &path, int width, int height, int channels, int depth, const uint8_t *raw)
{
    if (channels != 1 && channels != 3 && channels != 4)
        throw std::invalid_argument("PNG: 1, 3 or 4 channels");
    const std::size_t row = static_cast<std::size_t>(width) * channels * (depth / 8);

    std::vector<uint8_t> filtered;   // filter type 0 (none) before each row
    filtered.reserve((row + 1) * height);
    for (int y = 0; y < height; ++y) {
        filtered.push_back(0);
        filtered.insert(filtered.end(), raw + y * row, raw + (y + 1) * row);
    }
    mz_ulong packed_size = mz_compressBound(static_cast<mz_ulong>(filtered.size()));
    std::vector<uint8_t> packed(packed_size);
    if (mz_compress2(packed.data(), &packed_size, filtered.data(), static_cast<mz_ulong>(filtered.size()), 6) != MZ_OK)
        throw std::runtime_error("PNG: compression failed for " + path);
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

}   // namespace ecumene
