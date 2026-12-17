#include "wav.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace wtx {
namespace {

constexpr std::uint32_t kRate = 48000;
constexpr std::uint16_t kBits = 16;
constexpr std::uint16_t kChannels = 1;
constexpr std::uint16_t kFormatPcm = 1;
constexpr float kScale = 32767.0f;

struct Fmt {
    std::uint16_t format = 0;
    std::uint16_t channels = 0;
    std::uint32_t rate = 0;
    std::uint16_t bits = 0;
};

std::uint16_t le16(const std::vector<std::uint8_t>& b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8));
}

std::uint32_t le32(const std::vector<std::uint8_t>& b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16) | (static_cast<std::uint32_t>(b[at + 3]) << 24);
}

bool tagIs(const std::vector<std::uint8_t>& b, std::size_t at, const char* tag) {
    return std::equal(tag, tag + 4, b.begin() + static_cast<std::ptrdiff_t>(at));
}

std::vector<std::uint8_t> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open '" + path + "'");
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Fmt parseFmt(const std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t size) {
    if (size < 16) {
        throw std::runtime_error("WAV fmt chunk too small (" + std::to_string(size) + " bytes)");
    }
    return {le16(b, at), le16(b, at + 2), le32(b, at + 4), le16(b, at + 14)};
}

void checkFmt(const Fmt& f) {
    if (f.format != kFormatPcm) {
        throw std::runtime_error("unsupported WAV format tag " + std::to_string(f.format) +
                                 " (need PCM = 1)");
    }
    if (f.channels != kChannels) {
        throw std::runtime_error("unsupported WAV: " + std::to_string(f.channels) + " channels (need mono)");
    }
    if (f.bits != kBits) {
        throw std::runtime_error("unsupported WAV: " + std::to_string(f.bits) + "-bit samples (need 16-bit)");
    }
    if (f.rate != kRate) {
        throw std::runtime_error("unsupported WAV: " + std::to_string(f.rate) + " Hz (need 48000 Hz)");
    }
}

std::vector<float> decodeSamples(const std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t size) {
    std::vector<float> out(size / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto v = static_cast<std::int16_t>(le16(b, at + 2 * i));
        out[i] = std::max(-1.0f, static_cast<float>(v) / kScale);
    }
    return out;
}

void put16(std::vector<std::uint8_t>& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v & 0xFF));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}

void put32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    for (int s = 0; s < 32; s += 8) {
        b.push_back(static_cast<std::uint8_t>((v >> s) & 0xFF));
    }
}

void putTag(std::vector<std::uint8_t>& b, const char* tag) {
    b.insert(b.end(), tag, tag + 4);
}

} // namespace

std::vector<float> readWav(const std::string& path) {
    const auto b = readFile(path);
    if (b.size() < 12 || !tagIs(b, 0, "RIFF") || !tagIs(b, 8, "WAVE")) {
        throw std::runtime_error("'" + path + "' is not a RIFF/WAVE file");
    }
    bool haveFmt = false;
    std::size_t pos = 12;
    while (pos + 8 <= b.size()) {
        const std::uint32_t size = le32(b, pos + 4);
        const std::size_t body = pos + 8;
        if (size > b.size() - body) {
            throw std::runtime_error("truncated WAV: chunk extends past end of file");
        }
        if (tagIs(b, pos, "fmt ")) {
            checkFmt(parseFmt(b, body, size));
            haveFmt = true;
        } else if (tagIs(b, pos, "data")) {
            if (!haveFmt) {
                throw std::runtime_error("invalid WAV: data chunk before fmt chunk");
            }
            return decodeSamples(b, body, size);
        }
        pos = body + size + (size & 1U);
    }
    throw std::runtime_error(haveFmt ? "truncated WAV: no data chunk" : "invalid WAV: no fmt chunk");
}

void writeWav(const std::string& path, std::span<const float> samples) {
    const auto dataBytes = static_cast<std::uint32_t>(samples.size() * 2);
    std::vector<std::uint8_t> b;
    b.reserve(44 + dataBytes);
    putTag(b, "RIFF");
    put32(b, 36 + dataBytes);
    putTag(b, "WAVE");
    putTag(b, "fmt ");
    put32(b, 16);
    put16(b, kFormatPcm);
    put16(b, kChannels);
    put32(b, kRate);
    put32(b, kRate * kChannels * kBits / 8);
    put16(b, static_cast<std::uint16_t>(kChannels * kBits / 8));
    put16(b, kBits);
    putTag(b, "data");
    put32(b, dataBytes);
    for (const float s : samples) {
        const float c = std::isnan(s) ? 0.0f : std::clamp(s, -1.0f, 1.0f);
        put16(b, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(c * kScale))));
    }
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    if (!out) {
        throw std::runtime_error("cannot write '" + path + "'");
    }
}

} // namespace wtx
