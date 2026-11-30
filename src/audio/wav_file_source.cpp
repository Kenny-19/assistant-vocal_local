#include "audio/wav_file_source.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace av {
namespace {

std::uint32_t le16(const unsigned char* p) {
    return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8);
}

std::uint32_t le32(const unsigned char* p) {
    return le16(p) | (le16(p + 2) << 16);
}

void readExact(std::istream& input, unsigned char* dst, std::size_t size) {
    if (!input.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(size))) {
        throw std::runtime_error("Fichier WAV tronqué ou illisible.");
    }
}

}  // namespace

WavFileSource::WavFileSource(const std::string& path) : input_(path, std::ios::binary) {
    if (!input_) throw std::runtime_error("Impossible d'ouvrir le WAV : " + path);

    input_.seekg(0, std::ios::end);
    const auto fileSize = input_.tellg();
    input_.seekg(0);

    unsigned char header[12];
    readExact(input_, header, sizeof header);
    const auto riffSize = le32(header + 4);
    if (std::memcmp(header, "RIFF", 4) || std::memcmp(header + 8, "WAVE", 4) ||
        riffSize < 4 || fileSize < std::streamoff{riffSize} + 8) {
        throw std::runtime_error("En-tête RIFF/WAVE invalide ou tronqué.");
    }

    bool hasFormat = false;
    auto bytesLeft = riffSize - 4;
    while (bytesLeft >= 8) {
        unsigned char chunk[8];
        readExact(input_, chunk, sizeof chunk);
        bytesLeft -= 8;
        const auto size = le32(chunk + 4);
        const auto padding = size % 2;
        if (size > bytesLeft || padding > bytesLeft - size) {
            throw std::runtime_error("Bloc WAV hors des limites RIFF.");
        }

        auto skip = size + padding;
        if (std::memcmp(chunk, "fmt ", 4) == 0) {
            unsigned char format[16];
            if (size < sizeof format) throw std::runtime_error("Bloc fmt WAV incomplet.");
            readExact(input_, format, sizeof format);
            if (le16(format) != 1 || le16(format + 2) != 1 ||
                le32(format + 4) != kSampleRate || le32(format + 8) != kSampleRate * 2 ||
                le16(format + 12) != 2 || le16(format + 14) != 16) {
                throw std::runtime_error("Format attendu : WAV PCM 16 bits, mono, 16 kHz.");
            }
            hasFormat = true;
            skip -= sizeof format;
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            if (!hasFormat || padding) throw std::runtime_error("Bloc data WAV invalide.");
            remaining_ = size / 2;
            return;
        }
        input_.seekg(static_cast<std::streamoff>(skip), std::ios::cur);
        bytesLeft -= size + padding;
    }
    throw std::runtime_error("Bloc data WAV absent.");
}

std::size_t WavFileSource::read(float* dst, std::size_t count) {
    const auto total = std::min<std::size_t>(count, remaining_);
    std::array<unsigned char, 4096> bytes;
    for (std::size_t offset = 0; offset < total;) {
        const auto n = std::min(total - offset, bytes.size() / 2);
        readExact(input_, bytes.data(), n * 2);
        for (std::size_t i = 0; i < n; ++i) {
            auto value = static_cast<int>(le16(bytes.data() + i * 2));
            if (value >= 32768) value -= 65536;
            dst[offset + i] = static_cast<float>(value) / 32768.0f;
        }
        remaining_ -= static_cast<std::uint32_t>(n);
        offset += n;
    }
    return total;
}

}  // namespace av

namespace av {

std::vector<float> readWav(const std::string& path) {
    WavFileSource source(path);
    std::vector<float> samples;
    float block[4096];
    for (std::size_t n; (n = source.read(block, 4096)) > 0;) samples.insert(samples.end(), block, block + n);
    return samples;
}

void writeWav(const std::string& path, const std::vector<float>& samples) {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("Impossible d'écrire le WAV : " + path);
    auto put16 = [&](std::uint32_t v) {
        const char b[2] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF)};
        out.write(b, 2);
    };
    auto put32 = [&](std::uint32_t v) { put16(v & 0xFFFF); put16(v >> 16); };
    const auto dataBytes = static_cast<std::uint32_t>(samples.size() * 2);
    out.write("RIFF", 4); put32(36 + dataBytes); out.write("WAVE", 4);
    out.write("fmt ", 4); put32(16); put16(1); put16(1);
    put32(kSampleRate); put32(kSampleRate * 2); put16(2); put16(16);
    out.write("data", 4); put32(dataBytes);
    for (float s : samples) {
        const float clipped = std::max(-1.0f, std::min(1.0f, s));
        const auto value = static_cast<std::int16_t>(std::lround(clipped * 32767.0f));
        put16(static_cast<std::uint16_t>(value));
    }
    if (!out) throw std::runtime_error("Écriture du WAV incomplète : " + path);
}

}  // namespace av
