// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "listener/audio.h"
#include "listener/engine.h"
#include "listener/vad.h"
#include "shared/ipc/messages.h"

namespace tvk::listener {

struct PipelineOptions {
    std::filesystem::path modelsDir;
    std::string modelId;
    int threads = 2;
    std::string device;
    float sensitivity = 0.5f;
    float minSilenceSec = 0.25f;
    bool openMicrophone = true;  // false: only injected clips (tests without a microphone)
};

// Microphone -> VAD (open mic) or push-to-talk buffer -> engine -> Utterance messages.
class Pipeline {
public:
    explicit Pipeline(std::function<void(const ipc::Message&)> emit) : emit_(std::move(emit)) {}
    ~Pipeline();

    bool Start(const PipelineOptions& options, std::string* error);
    void Stop();

    void SetVocabulary(std::uint32_t generation, const std::vector<std::string>& phrases);
    void SetListening(bool pushToTalk, bool active, float sensitivity);
    void PushToTalk(bool down);
    void InjectClip(const std::string& path);
    void Teach(const std::string& key, int takes);
    void SetLevelMeter(bool enabled) { levelMeter_ = enabled; }
    void SetDevice(const std::string& name);
    [[nodiscard]] ipc::Devices GetDevices() const;

    [[nodiscard]] std::string EngineName() const { return engine_ ? engine_->Name() : "none"; }
    [[nodiscard]] std::string ModelId() const { return options_.modelId; }

private:
    void Worker();
    // Tells the plugin when Windows reports the microphone muted, and when it isn't any more.
    void CheckForSilence(const std::vector<float>& samples);
    void HandleSegment(std::vector<float> pcm, const char* source, double endMs);
    void EmitUtterance(const EngineResult& r, const char* source, double endMs, const std::string& note);

    std::function<void(const ipc::Message&)> emit_;
    PipelineOptions options_;
    std::unique_ptr<IEngine> engine_;
    Vad vad_;
    AudioCapture capture_;
    std::thread worker_;
    std::atomic<bool> running_{ false };

    std::mutex mutex_;  // guards the fields below
    std::condition_variable cv_;
    bool pushToTalkMode_ = false;
    bool active_ = true;
    bool pttDown_ = false;
    bool pttReleased_ = false;
    float sensitivity_ = 0.5f;
    bool sensitivityChanged_ = false;
    std::deque<std::string> clips_;
    std::string pendingDevice_;
    bool deviceChanged_ = false;
    std::uint32_t generation_ = 0;

    std::atomic<bool> levelMeter_{ false };
    std::vector<float> pttBuffer_;
    std::size_t silentSamples_ = 0;  // worker thread only
    double lastSegmentEndMs_ = 0.0;  // worker thread only
    bool micMuted_ = false;

    // Teach
    std::string teachKey_;
    int teachLeft_ = 0;
    int teachTakes_ = 0;
    double teachDeadline_ = 0.0;
    std::vector<std::string> teachTranscripts_;
};

}  // namespace tvk::listener
