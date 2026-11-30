#include "dsp/vad.hpp"

#include <algorithm>
#include <cmath>

namespace av::dsp {

float levelDb(const float* samples, std::size_t count) {
    if (count == 0) return -120.0f;
    double sum = 0.0;
    for (std::size_t i = 0; i < count; ++i) sum += static_cast<double>(samples[i]) * samples[i];
    return static_cast<float>(10.0 * std::log10(sum / static_cast<double>(count) + 1e-12));
}

float NoiseFloor::update(float frameDb) {
    if (!initialized_) {
        floor_ = frameDb;
        initialized_ = true;
    } else if (frameDb < floor_) {
        floor_ += 0.3f * (frameDb - floor_);    // descente rapide
    } else {
        floor_ += 0.005f * (frameDb - floor_);  // montée lente (constante ≈ 200 trames = 2 s)
    }
    return floor_;
}

std::vector<float> trimSilence(const std::vector<float>& samples, int sampleRate) {
    const auto frame = static_cast<std::size_t>(sampleRate / 100);  // 10 ms
    const std::size_t frames = samples.size() / frame;
    if (frames == 0) return {};

    std::vector<float> levels(frames);
    for (std::size_t f = 0; f < frames; ++f) levels[f] = levelDb(&samples[f * frame], frame);
    std::vector<float> sorted = levels;
    std::sort(sorted.begin(), sorted.end());
    const float peak = sorted.back();
    const float noise = sorted[frames / 10];  // 10e centile ≈ bruit de fond
    if (peak < -55.0f) return {};
    const float threshold = std::max(peak - 25.0f, noise + 8.0f);

    std::size_t first = frames, last = 0;
    for (std::size_t f = 0; f < frames; ++f) {
        if (levels[f] >= threshold) {
            first = std::min(first, f);
            last = f;
        }
    }
    if (first == frames) return {};
    const std::size_t margin = 5;  // 50 ms
    first = first > margin ? first - margin : 0;
    last = std::min(frames - 1, last + margin);
    return {samples.begin() + static_cast<std::ptrdiff_t>(first * frame),
            samples.begin() + static_cast<std::ptrdiff_t>((last + 1) * frame)};
}

Endpointer::Endpointer(EndpointConfig config) : config_(config) {}

void Endpointer::reset() {
    pending_.clear();
    noise_.reset();
    state_ = State::Waiting;
    elapsedMs_ = speechMs_ = silenceMs_ = 0;
}

Endpointer::State Endpointer::feed(const float* samples, std::size_t count) {
    const auto frame = static_cast<std::size_t>(config_.sampleRate / 100);
    pending_.insert(pending_.end(), samples, samples + count);
    std::size_t offset = 0;
    while (offset + frame <= pending_.size() &&
           (state_ == State::Waiting || state_ == State::Speaking)) {
        const float level = levelDb(&pending_[offset], frame);
        offset += frame;
        elapsedMs_ += 10;
        const bool calibrating = elapsedMs_ <= config_.calibrationMs;
        const float threshold = std::max(config_.minSpeechDb, noise_.value() + config_.marginDb);
        const bool voiced = !calibrating && noise_.initialized() && level >= threshold;
        if (!voiced) noise_.update(level);  // le bruit s'apprend hors parole

        if (state_ == State::Waiting) {
            if (voiced) state_ = State::Speaking;
            else if (elapsedMs_ >= config_.noSpeechTimeoutMs) state_ = State::Timeout;
        } else {
            speechMs_ += 10;
            silenceMs_ = voiced ? 0 : silenceMs_ + 10;
            if (silenceMs_ >= config_.silenceToEndMs || speechMs_ >= config_.maxSpeechMs) {
                state_ = State::Done;
            }
        }
    }
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(offset));
    return state_;
}

}  // namespace av::dsp
