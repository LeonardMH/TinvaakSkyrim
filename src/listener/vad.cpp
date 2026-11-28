// SPDX-License-Identifier: MIT
#include "listener/vad.h"

#include <algorithm>

#include "sherpa-onnx/c-api/c-api.h"

#include "listener/util.h"

namespace tvk::listener {

namespace {
constexpr int kWindow = 512;  // Silero window at 16 kHz
constexpr std::int64_t kPreRoll = 16000 * 3 / 10;     // 300 ms before the detected start
constexpr std::size_t kHistory = 16000 * 20;          // keep 20 s
}

Vad::~Vad()
{
    if (vad_) SherpaOnnxDestroyVoiceActivityDetector(vad_);
}

bool Vad::Load(const std::filesystem::path& model, float sensitivity, float minSilenceSec, std::string* error)
{
    model_ = model;
    sensitivity_ = std::clamp(sensitivity, 0.0f, 1.0f);
    minSilence_ = minSilenceSec;
    return Create(error);
}

bool Vad::Create(std::string* error)
{
    if (vad_) {
        SherpaOnnxDestroyVoiceActivityDetector(vad_);
        vad_ = nullptr;
    }
    const auto path = PathUtf8(model_);
    SherpaOnnxVadModelConfig cfg{};
    cfg.silero_vad.model = path.c_str();
    // Sensitivity 0..1 maps to a speech probability threshold of 0.75..0.25.
    cfg.silero_vad.threshold = 0.75f - 0.5f * sensitivity_;
    cfg.silero_vad.min_silence_duration = minSilence_;
    cfg.silero_vad.min_speech_duration = 0.15f;
    cfg.silero_vad.max_speech_duration = 8.0f;
    cfg.silero_vad.window_size = kWindow;
    cfg.sample_rate = 16000;
    cfg.num_threads = 1;
    cfg.provider = "cpu";
    vad_ = SherpaOnnxCreateVoiceActivityDetector(&cfg, 30.0f);
    if (!vad_) {
        if (error) *error = "voice activity model could not load: " + path;
        return false;
    }
    pending_.clear();
    history_.clear();
    historyStart_ = 0;
    accepted_ = 0;
    return true;
}

void Vad::SetSensitivity(float sensitivity)
{
    sensitivity = std::clamp(sensitivity, 0.0f, 1.0f);
    if (std::abs(sensitivity - sensitivity_) < 0.001f) return;
    sensitivity_ = sensitivity;
    Create(nullptr);
}

void Vad::Accept(const float* samples, std::size_t n)
{
    if (!vad_) return;
    pending_.insert(pending_.end(), samples, samples + n);
    std::size_t used = 0;
    while (pending_.size() - used >= kWindow) {
        SherpaOnnxVoiceActivityDetectorAcceptWaveform(vad_, pending_.data() + used, kWindow);
        history_.insert(history_.end(), pending_.begin() + static_cast<std::ptrdiff_t>(used),
                        pending_.begin() + static_cast<std::ptrdiff_t>(used + kWindow));
        accepted_ += kWindow;
        used += kWindow;
    }
    if (history_.size() > kHistory) {
        const auto drop = history_.size() - kHistory;
        history_.erase(history_.begin(), history_.begin() + static_cast<std::ptrdiff_t>(drop));
        historyStart_ += static_cast<std::int64_t>(drop);
    }
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(used));
}

bool Vad::SpeechActive() const { return vad_ && SherpaOnnxVoiceActivityDetectorDetected(vad_) != 0; }

std::optional<std::vector<float>> Vad::Pop()
{
    if (!vad_ || SherpaOnnxVoiceActivityDetectorEmpty(vad_)) {
        return std::nullopt;
    }
    const auto* seg = SherpaOnnxVoiceActivityDetectorFront(vad_);
    std::vector<float> out;
    if (seg && seg->samples && seg->n > 0) {
        // Prefer our own copy with pre-roll; fall back to the detector's samples.
        const std::int64_t from = std::max<std::int64_t>(seg->start - kPreRoll, historyStart_);
        const std::int64_t to = std::min<std::int64_t>(seg->start + seg->n, historyStart_ + static_cast<std::int64_t>(history_.size()));
        if (seg->start >= historyStart_ && to > from) {
            out.assign(history_.begin() + (from - historyStart_), history_.begin() + (to - historyStart_));
        } else {
            out.assign(seg->samples, seg->samples + seg->n);
        }
    }
    if (seg) SherpaOnnxDestroySpeechSegment(seg);
    SherpaOnnxVoiceActivityDetectorPop(vad_);
    return out;
}

void Vad::Flush()
{
    if (vad_) SherpaOnnxVoiceActivityDetectorFlush(vad_);
}

void Vad::Reset()
{
    if (vad_) SherpaOnnxVoiceActivityDetectorReset(vad_);
    pending_.clear();
    history_.clear();
    historyStart_ = 0;
    accepted_ = 0;
}

}  // namespace tvk::listener
