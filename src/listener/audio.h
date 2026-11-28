// SPDX-License-Identifier: MIT
#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace tvk::listener {

inline constexpr int kSampleRate = 16000;

// Microphone capture at 16 kHz mono float (WASAPI through miniaudio).
class AudioCapture {
public:
    AudioCapture();
    ~AudioCapture();
    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // Empty name: the system default device. Returns false with a reason.
    bool Start(const std::string& deviceName, std::string* error);
    void Stop();
    [[nodiscard]] bool Running() const noexcept { return running_; }
    [[nodiscard]] std::string DeviceName() const { return deviceName_; }
    // Whether Windows has this microphone muted (nullopt: couldn't tell). A muted device still
    // opens and delivers samples, all exactly zero.
    [[nodiscard]] std::optional<bool> MutedInWindows() const;

    // Blocks up to timeoutMs for captured samples; returns what is available (maybe empty).
    std::vector<float> Read(int timeoutMs);
    void Discard();

    [[nodiscard]] static std::vector<std::string> ListDevices();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool running_ = false;
    std::string deviceName_;
    std::wstring endpointId_;  // the WASAPI endpoint; empty for the default device

    friend void OnCapture(void*, const float*, unsigned);
    void Push(const float* data, unsigned frames);

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<float> queue_;
};

// Reads any WAV (or other miniaudio-supported file) as 16 kHz mono float.
[[nodiscard]] std::optional<std::vector<float>> ReadAudioFile(const std::filesystem::path& path, std::string* error = nullptr);
// Writes 16 kHz mono 16-bit PCM WAV.
bool WriteWav(const std::filesystem::path& path, const std::vector<float>& samples, std::string* error = nullptr);

}  // namespace tvk::listener
