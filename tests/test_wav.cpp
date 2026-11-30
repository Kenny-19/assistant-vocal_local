#include "audio/wav_file_source.hpp"
#include "test.hpp"

#include <cstdlib>
#include <stdexcept>
#include <unistd.h>

namespace {

class WavFixture {
public:
    explicit WavFixture(const std::string& bytes) {
        const int descriptor = mkstemp(path);
        if (descriptor == -1) throw std::runtime_error("Impossible de créer le WAV de test.");
        close(descriptor);
        std::ofstream output(path, std::ios::binary);
        output << bytes;
    }
    ~WavFixture() { unlink(path); }

    char path[sizeof "/tmp/kenny-wav.XXXXXX"] = "/tmp/kenny-wav.XXXXXX";
};

std::string sampleWav() {
    // RIFF contient fmt, un bloc inconnu de taille impaire et quatre échantillons.
    const char bytes[] =
        "RIFF\x38\0\0\0WAVE"
        "fmt \x10\0\0\0\x01\0\x01\0\x80\x3e\0\0\0\x7d\0\0\x02\0\x10\0"
        "JUNK\x03\0\0\0" "abc\0"
        "data\x08\0\0\0\0\x80\0\0\0\x40\xff\x7f";
    return {bytes, sizeof bytes - 1};
}

void checkRejected(const std::string& bytes) {
    const WavFixture fixture(bytes);
    try {
        const av::WavFileSource source(fixture.path);
        CHECK(false);
    } catch (const std::runtime_error&) {
        CHECK(true);
    }
}

}  // namespace

TEST(wav_normalise_et_lit_par_blocs) {
    const WavFixture fixture(sampleWav());
    av::WavFileSource source(fixture.path);
    float samples[3]{};
    CHECK_EQ(source.read(samples, 0), 0u);
    CHECK_EQ(source.read(samples, 3), 3u);
    CHECK_EQ(samples[0], -1.0f);
    CHECK_EQ(samples[1], 0.0f);
    CHECK_EQ(samples[2], 0.5f);
    CHECK_EQ(source.read(samples, 3), 1u);
    CHECK_EQ(samples[0], 32767.0f / 32768.0f);
    CHECK_EQ(source.read(samples, 3), 0u);
}

TEST(wav_refuse_pcm_stereo) {
    auto bytes = sampleWav();
    bytes[22] = 2;
    checkRejected(bytes);
}

TEST(wav_refuse_fichier_tronque_et_bloc_hors_riff) {
    auto bytes = sampleWav();
    bytes.pop_back();
    checkRejected(bytes);

    bytes = sampleWav();
    bytes[40] = 100;
    checkRejected(bytes);
}
