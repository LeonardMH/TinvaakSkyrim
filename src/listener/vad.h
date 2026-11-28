// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct SherpaOnnxVoiceActivityDetector;

namespace tvk::listener {

// Silero VAD through sherpa-onnx. Cuts the microphone stream into utterances.
class Vad {
public:
    Vad() = default;
    ~Vad();
    Vad(const Vad&) = delete;
    Vad& operator=(const Vad&) = delete;

    // sensitivity 0..1: higher hears quieter speech. minSilenceSec ends an utterance.
    bool Load(const std::filesystem::path& model, float sensitivity, float minSilenceSec, std::string* error);
    void SetSensitivity(float sensitivity);
    void Accept(const float* samples, std::size_t n);
    [[nodiscard]] bool SpeechActive() const;
    // A finished utterance, if one is ready.
    [[nodiscard]] std::optional<std::vector<float>> Pop();
    void Flush();   // end the current utterance now
    void Reset();

private:
    bool Create(std::string* error);

    // Recent audio, so a segment can include the moments before the VAD noticed speech
    // (Silero reacts a little late and the first consonant would be lost).
    std::vector<float> history_;
    std::int64_t historyStart_ = 0;   // stream index of history_[0]
    std::int64_t accepted_ = 0;       // samples given to the detector since create/reset

    std::filesystem::path model_;
    float sensitivity_ = 0.5f;
    float minSilence_ = 0.25f;
    const SherpaOnnxVoiceActivityDetector* vad_ = nullptr;
    std::vector<float> pending_;
};

}  // namespace tvk::listener
