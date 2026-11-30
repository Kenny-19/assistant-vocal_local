#pragma once

#include "audio/interfaces.hpp"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace av {

// WAV RIFF, PCM signé 16 bits, mono à 16 kHz. Les erreurs lèvent
// std::runtime_error. La fin normale du bloc data est signalée par read == 0.
class WavFileSource final : public AudioSource {
public:
    explicit WavFileSource(const std::string& path);
    std::size_t read(float* dst, std::size_t count) override;

private:
    std::ifstream input_;
    std::uint32_t remaining_ = 0;
};

}  // namespace av

namespace av {

// Lit tout un fichier (même format exigé que WavFileSource).
std::vector<float> readWav(const std::string& path);

// Écrit un WAV PCM 16 bits mono 16 kHz ; valeurs écrêtées à [-1, 1].
// Lève std::runtime_error si l'écriture échoue.
void writeWav(const std::string& path, const std::vector<float>& samples);

}  // namespace av
