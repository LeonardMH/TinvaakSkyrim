// SPDX-License-Identifier: MIT
#include "listener/audio.h"

#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include "listener/util.h"

namespace tvk::listener {

namespace {
constexpr std::size_t kMaxQueuedSamples = static_cast<std::size_t>(kSampleRate) * 30;  // 30 s
}

struct AudioCapture::Impl {
    ma_context context{};
    bool contextReady = false;
    ma_device device{};
    bool deviceReady = false;
};

void OnCapture(void* user, const float* data, unsigned frames) { static_cast<AudioCapture*>(user)->Push(data, frames); }

namespace {
void DataCallback(ma_device* device, void*, const void* input, ma_uint32 frames)
{
    if (input) {
        OnCapture(device->pUserData, static_cast<const float*>(input), frames);
    }
}
}  // namespace

AudioCapture::AudioCapture() : impl_(std::make_unique<Impl>()) {}

AudioCapture::~AudioCapture() { Stop(); }

void AudioCapture::Push(const float* data, unsigned frames)
{
    {
        std::lock_guard lock(mutex_);
        queue_.insert(queue_.end(), data, data + frames);
        if (queue_.size() > kMaxQueuedSamples) {
            queue_.erase(queue_.begin(), queue_.begin() + static_cast<std::ptrdiff_t>(queue_.size() - kMaxQueuedSamples));
        }
    }
    cv_.notify_one();
}

std::vector<float> AudioCapture::Read(int timeoutMs)
{
    std::unique_lock lock(mutex_);
    cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return !queue_.empty(); });
    std::vector<float> out(queue_.begin(), queue_.end());
    queue_.clear();
    return out;
}

void AudioCapture::Discard()
{
    std::lock_guard lock(mutex_);
    queue_.clear();
}

bool AudioCapture::Start(const std::string& deviceName, std::string* error)
{
    Stop();
    if (ma_context_init(nullptr, 0, nullptr, &impl_->context) != MA_SUCCESS) {
        if (error) *error = "audio context failed to start";
        return false;
    }
    impl_->contextReady = true;

    ma_device_info* playback = nullptr;
    ma_device_info* capture = nullptr;
    ma_uint32 playbackCount = 0, captureCount = 0;
    ma_device_id chosen{};
    bool haveId = false;
    deviceName_ = "default";
    endpointId_.clear();
    if (ma_context_get_devices(&impl_->context, &playback, &playbackCount, &capture, &captureCount) == MA_SUCCESS) {
        for (ma_uint32 i = 0; i < captureCount; ++i) {
            if (!deviceName.empty() && deviceName == capture[i].name) {
                chosen = capture[i].id;
                haveId = true;
                deviceName_ = capture[i].name;
                endpointId_ = reinterpret_cast<const wchar_t*>(capture[i].id.wasapi);
            } else if (deviceName.empty() && capture[i].isDefault) {
                deviceName_ = capture[i].name;
            }
        }
    }
    if (!deviceName.empty() && !haveId) {
        Warn("microphone '{}' not found, using the default", deviceName);
    }

    ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = 1;
    cfg.capture.pDeviceID = haveId ? &chosen : nullptr;
    cfg.sampleRate = kSampleRate;
    cfg.dataCallback = DataCallback;
    cfg.pUserData = this;
    cfg.periodSizeInMilliseconds = 20;
    if (ma_device_init(&impl_->context, &cfg, &impl_->device) != MA_SUCCESS) {
        if (error) *error = "microphone could not be opened";
        Stop();
        return false;
    }
    impl_->deviceReady = true;
    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        if (error) *error = "microphone could not be started";
        Stop();
        return false;
    }
    running_ = true;
    Info("microphone: {}", deviceName_);
    return true;
}

void AudioCapture::Stop()
{
    if (impl_->deviceReady) {
        ma_device_uninit(&impl_->device);
        impl_->deviceReady = false;
    }
    if (impl_->contextReady) {
        ma_context_uninit(&impl_->context);
        impl_->contextReady = false;
    }
    running_ = false;
}

std::vector<std::string> AudioCapture::ListDevices()
{
    std::vector<std::string> names;
    ma_context context;
    if (ma_context_init(nullptr, 0, nullptr, &context) != MA_SUCCESS) {
        return names;
    }
    ma_device_info* playback = nullptr;
    ma_device_info* capture = nullptr;
    ma_uint32 playbackCount = 0, captureCount = 0;
    if (ma_context_get_devices(&context, &playback, &playbackCount, &capture, &captureCount) == MA_SUCCESS) {
        for (ma_uint32 i = 0; i < captureCount; ++i) {
            names.emplace_back(capture[i].name);
        }
    }
    ma_context_uninit(&context);
    return names;
}

std::optional<std::vector<float>> ReadAudioFile(const std::filesystem::path& path, std::string* error)
{
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 1, kSampleRate);
    ma_decoder decoder;
    if (ma_decoder_init_file_w(path.wstring().c_str(), &cfg, &decoder) != MA_SUCCESS) {
        if (error) *error = "cannot open " + PathUtf8(path);
        return std::nullopt;
    }
    std::vector<float> out;
    float buf[4096];
    for (;;) {
        ma_uint64 read = 0;
        if (ma_decoder_read_pcm_frames(&decoder, buf, std::size(buf), &read) != MA_SUCCESS || read == 0) {
            break;
        }
        out.insert(out.end(), buf, buf + read);
    }
    ma_decoder_uninit(&decoder);
    return out;
}

bool WriteWav(const std::filesystem::path& path, const std::vector<float>& samples, std::string* error)
{
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    ma_encoder_config cfg = ma_encoder_config_init(ma_encoding_format_wav, ma_format_s16, 1, kSampleRate);
    ma_encoder encoder;
    if (ma_encoder_init_file_w(path.wstring().c_str(), &cfg, &encoder) != MA_SUCCESS) {
        if (error) *error = "cannot write " + PathUtf8(path);
        return false;
    }
    std::vector<ma_int16> pcm(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        pcm[i] = static_cast<ma_int16>(std::clamp(samples[i], -1.0f, 1.0f) * 32767.0f);
    }
    ma_uint64 written = 0;
    ma_encoder_write_pcm_frames(&encoder, pcm.data(), pcm.size(), &written);
    ma_encoder_uninit(&encoder);
    return written == pcm.size();
}

}  // namespace tvk::listener
