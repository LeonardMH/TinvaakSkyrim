// SPDX-License-Identifier: MIT
#include "listener/pipeline.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>

#include "listener/util.h"

namespace tvk::listener {

namespace {
constexpr double kTeachTimeoutMs = 25000.0;
constexpr std::size_t kMinPttSamples = kSampleRate / 5;  // 200 ms
constexpr std::size_t kMaxPttSamples = kSampleRate * 10;
constexpr std::size_t kMuteCheckSamples = kSampleRate * 2;  // ask Windows after 2 s of exact zeros
// A segment whose speech part never gets above -60 dBFS is not speech. Headsets with a noise
// gate (the G733 is one) send exact zeros once the room goes quiet, about a second after the
// last word, and the voice detector can read a third of a second of those zeros as more speech;
// the recognizer writes "and" for it.
constexpr float kSilentPeak = 0.001f;
}  // namespace

Pipeline::~Pipeline() { Stop(); }

bool Pipeline::Start(const PipelineOptions& options, std::string* error)
{
    options_ = options;
    sensitivity_ = options.sensitivity;
    if (!vad_.Load(options.modelsDir / "silero_vad.onnx", options.sensitivity, options.minSilenceSec, error)) {
        return false;
    }
    EngineConfig cfg;
    cfg.modelDir = options.modelsDir / FromUtf8(options.modelId);
    cfg.threads = options.threads;
    if (!ReadModelConfig(cfg.modelDir, cfg.model, error)) {
        return false;
    }
    engine_ = CreateEngine(cfg.model);
    if (!engine_) {
        if (error) *error = "unknown engine in " + PathUtf8(cfg.modelDir / "model.json");
        return false;
    }
    const double t0 = NowMs();
    if (!engine_->Load(cfg, error)) {
        engine_.reset();
        return false;
    }
    Info("model {} loaded in {:.0f} ms ({})", options.modelId, NowMs() - t0, engine_->Name());
    if (options.openMicrophone) {
        std::string micError;
        if (!capture_.Start(options.device, &micError)) {
            Warn("{}", micError);
            emit_(ipc::Error{ "mic", micError });
        }
    }
    running_ = true;
    worker_ = std::thread([this] { Worker(); });
    return true;
}

void Pipeline::Stop()
{
    if (running_.exchange(false)) {
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    capture_.Stop();
}

void Pipeline::SetVocabulary(std::uint32_t generation, const std::vector<std::string>& phrases)
{
    if (engine_) engine_->SetBias(phrases);
    std::lock_guard lock(mutex_);
    generation_ = generation;
}

void Pipeline::SetListening(bool pushToTalk, bool active, float sensitivity)
{
    std::lock_guard lock(mutex_);
    pushToTalkMode_ = pushToTalk;
    active_ = active;
    if (std::abs(sensitivity - sensitivity_) > 0.001f) {
        sensitivity_ = sensitivity;
        sensitivityChanged_ = true;
    }
}

void Pipeline::PushToTalk(bool down)
{
    std::lock_guard lock(mutex_);
    if (pttDown_ && !down) pttReleased_ = true;
    pttDown_ = down;
}

void Pipeline::InjectClip(const std::string& path)
{
    {
        std::lock_guard lock(mutex_);
        clips_.push_back(path);
    }
    cv_.notify_all();
}

void Pipeline::Teach(const std::string& key, int takes)
{
    std::lock_guard lock(mutex_);
    if (takes <= 0) {  // cancelled: the utterances are commands again
        teachLeft_ = 0;
        teachKey_.clear();
        teachTranscripts_.clear();
        return;
    }
    teachKey_ = key;
    teachLeft_ = takes;
    teachTakes_ = teachLeft_;
    teachDeadline_ = NowMs() + kTeachTimeoutMs;
    teachTranscripts_.clear();
}

void Pipeline::SetDevice(const std::string& name)
{
    std::lock_guard lock(mutex_);
    pendingDevice_ = name;
    deviceChanged_ = true;
}

ipc::Devices Pipeline::GetDevices() const { return ipc::Devices{ AudioCapture::ListDevices(), capture_.DeviceName() }; }

void Pipeline::EmitUtterance(const EngineResult& r, const char* source, double endMs, const std::string& note)
{
    ipc::Utterance u;
    {
        std::lock_guard lock(mutex_);
        u.generation = generation_;
    }
    for (const auto& h : r.nbest) u.hypotheses.push_back({ h.text, h.confidence });
    u.audioSec = r.audioSec;
    u.decodeMs = r.decodeMs;
    u.latencyMs = static_cast<float>(NowMs() - endMs);
    u.source = source;
    // Every hypothesis with its confidence, and how loud the segment was: what the plugin's
    // matcher gets, for reading misses afterwards.
    std::string heard;
    for (const auto& h : r.nbest) {
        heard += std::format("{}{} ({:.2f})", heard.empty() ? "" : " | ", h.text, h.confidence);
    }
    Info("[{}] {:.2f}s audio, {:.0f} ms decode{}: {}", source, r.audioSec, r.decodeMs, note,
         heard.empty() ? std::string("(nothing)") : heard);
    emit_(u);
}

void Pipeline::HandleSegment(std::vector<float> pcm, const char* source, double endMs)
{
    if (!engine_ || pcm.empty()) return;
    const bool fromMic = std::string_view(source) != "clip";
    // Loudness (dBFS, without the pre-roll) and the gap since the previous segment ended.
    std::string note;
    {
        const std::size_t skip = std::min<std::size_t>(pcm.size() / 2, kSampleRate * 3 / 10);
        double e = 0.0;
        float peak = 0.0f;
        for (std::size_t i = skip; i < pcm.size(); ++i) {
            e += static_cast<double>(pcm[i]) * pcm[i];
            peak = std::max(peak, std::abs(pcm[i]));
        }
        const double rms = std::sqrt(e / static_cast<double>(std::max<std::size_t>(1, pcm.size() - skip)));
        const auto db = [](double v) { return v > 0.0 ? 20.0 * std::log10(v) : -120.0; };
        if (fromMic && peak < kSilentPeak) {
            Info("[{}] {:.2f}s segment dropped: silent ({:.0f} dB peak)", source,
                 static_cast<double>(pcm.size()) / kSampleRate, db(peak));
            return;
        }
        note = std::format(", {:.0f} dB rms, {:.0f} dB peak", db(rms), db(peak));
        const double start = endMs - static_cast<double>(pcm.size() - skip) * 1000.0 / kSampleRate;
        if (lastSegmentEndMs_ > 0.0 && std::string_view(source) == "mic") {
            note += std::format(", {:.2f}s after the last", std::max(0.0, start - lastSegmentEndMs_) / 1000.0);
        }
        if (std::string_view(source) == "mic") lastSegmentEndMs_ = endMs;
    }
    // Teach takes the next utterances and returns what the recognizer wrote for them, both the
    // biased and the plain decode (play matches both), with each take reported as it comes.
    {
        std::unique_lock lock(mutex_);
        if (teachLeft_ > 0) {
            lock.unlock();
            const auto r = engine_->Decode(pcm);
            lock.lock();
            if (teachLeft_ == 0) return;  // timed out meanwhile
            std::optional<ipc::TeachTake> take;
            if (!r.nbest.empty()) {
                for (const auto& h : r.nbest) {
                    if (!h.text.empty() && std::ranges::find(teachTranscripts_, h.text) == teachTranscripts_.end()) {
                        teachTranscripts_.push_back(h.text);
                    }
                }
                --teachLeft_;
                take = ipc::TeachTake{ teachKey_, teachTakes_ - teachLeft_, teachTakes_, r.nbest.front().text };
            }
            std::optional<ipc::TeachResult> done;
            if (teachLeft_ == 0) {
                done = ipc::TeachResult{ teachKey_, teachTranscripts_, true, "" };
                teachKey_.clear();
            }
            lock.unlock();
            if (take) emit_(*take);
            if (done) emit_(*done);
            return;  // the audio is dropped here: nothing is written to disk
        }
    }
    const auto r = engine_->Decode(pcm);
    EmitUtterance(r, source, endMs, note);
}

void Pipeline::CheckForSilence(const std::vector<float>& samples)
{
    // A muted microphone, in Windows or with a headset's mute button (which headsets like the
    // G733 mirror into Windows), still delivers samples, all exactly zero. Exact zeros alone prove
    // nothing: a headset's noise gate sends them whenever the room is quiet. So during a stretch of
    // zeros, ask Windows every 2 s, and report only its mute switch.
    const bool silent = std::all_of(samples.begin(), samples.end(), [](float x) { return x == 0.0f; });
    if (!silent) {
        silentSamples_ = 0;
        if (micMuted_) {
            micMuted_ = false;
            Info("microphone: unmuted");
            emit_(ipc::MicStatus{ true, "" });
        }
        return;
    }
    silentSamples_ += samples.size();
    if (silentSamples_ < kMuteCheckSamples) return;
    silentSamples_ = 0;
    const bool muted = capture_.MutedInWindows().value_or(false);
    if (muted == micMuted_) return;
    micMuted_ = muted;
    if (muted) {
        Warn("microphone muted in Windows or on the headset ({})", capture_.DeviceName());
        emit_(ipc::MicStatus{ false, "muted in Windows or on the headset" });
    } else {
        Info("microphone: unmuted");
        emit_(ipc::MicStatus{ true, "" });
    }
}

void Pipeline::Worker()
{
    double lastLevel = NowMs();
    while (running_) {
        // Injected clips (tests): decoded like microphone audio, VAD-trimmed.
        std::string clip;
        bool ptt = false, active = true, released = false, down = false, devChange = false, sensChange = false;
        bool teaching = false;
        float sens = 0.5f;
        std::string device;
        {
            std::lock_guard lock(mutex_);
            if (!clips_.empty()) {
                clip = clips_.front();
                clips_.pop_front();
            }
            ptt = pushToTalkMode_;
            active = active_;
            teaching = teachLeft_ > 0;
            released = pttReleased_;
            pttReleased_ = false;
            down = pttDown_;
            devChange = deviceChanged_;
            deviceChanged_ = false;
            device = pendingDevice_;
            sensChange = sensitivityChanged_;
            sensitivityChanged_ = false;
            sens = sensitivity_;
            if (teachLeft_ > 0 && NowMs() > teachDeadline_) {
                emit_(ipc::TeachResult{ teachKey_, teachTranscripts_, false, "timed out" });
                teachLeft_ = 0;
                teachKey_.clear();
            }
        }
        if (sensChange) vad_.SetSensitivity(sens);
        if (devChange) {
            std::string err;
            capture_.Stop();
            if (!capture_.Start(device, &err)) emit_(ipc::Error{ "mic", err });
        }
        if (!clip.empty()) {
            std::string err;
            auto pcm = ReadAudioFile(FromUtf8(clip), &err);
            if (!pcm) {
                emit_(ipc::Error{ "clip", err });
            } else {
                Vad trim;
                std::vector<float> speech;
                if (trim.Load(options_.modelsDir / "silero_vad.onnx", 0.5f, 0.25f, nullptr)) {
                    std::vector<float> padded(static_cast<std::size_t>(kSampleRate) / 4, 0.0f);
                    padded.insert(padded.end(), pcm->begin(), pcm->end());
                    padded.insert(padded.end(), static_cast<std::size_t>(kSampleRate), 0.0f);
                    trim.Accept(padded.data(), padded.size());
                    trim.Flush();
                    while (auto seg = trim.Pop()) speech.insert(speech.end(), seg->begin(), seg->end());
                }
                HandleSegment(speech.empty() ? std::move(*pcm) : std::move(speech), "clip", NowMs());
            }
            continue;
        }

        if (!capture_.Running()) {
            std::unique_lock lock(mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(100));
            continue;
        }
        auto samples = capture_.Read(50);
        if (samples.empty()) continue;
        CheckForSilence(samples);

        if (levelMeter_ && NowMs() - lastLevel >= 100.0) {
            double e = 0.0;
            for (float s : samples) e += static_cast<double>(s) * s;
            const float rms = static_cast<float>(std::sqrt(e / static_cast<double>(samples.size())));
            emit_(ipc::Level{ rms, vad_.SpeechActive() });
            lastLevel = NowMs();
        }

        if (!active && !teaching) {
            // Menus, pause, mute: never listen (Teach still does, from the menu that started it).
            vad_.Reset();
            pttBuffer_.clear();
            continue;
        }
        if (ptt && !teaching) {
            if (down) {
                pttBuffer_.insert(pttBuffer_.end(), samples.begin(), samples.end());
                if (pttBuffer_.size() > kMaxPttSamples) {
                    pttBuffer_.erase(pttBuffer_.begin(), pttBuffer_.begin() + static_cast<std::ptrdiff_t>(pttBuffer_.size() - kMaxPttSamples));
                }
            }
            if (released) {
                if (pttBuffer_.size() >= kMinPttSamples) {
                    HandleSegment(std::move(pttBuffer_), "ptt", NowMs());
                }
                pttBuffer_.clear();
            }
            continue;
        }
        vad_.Accept(samples.data(), samples.size());
        while (auto seg = vad_.Pop()) {
            // The segment ends once min-silence has passed; count latency from the last speech.
            const double endMs = NowMs() - options_.minSilenceSec * 1000.0;
            HandleSegment(std::move(*seg), "mic", endMs);
        }
    }
}

}  // namespace tvk::listener
