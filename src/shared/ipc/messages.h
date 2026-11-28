// SPDX-License-Identifier: MIT
// Messages between Tinvaak.dll (client) and TinvaakListener.exe (server) over the named pipe
// \\.\pipe\Tinvaak-<game pid>. Each message is a little-endian uint32 length, then UTF-8 JSON
// with a "type" field.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tvk::ipc {

inline constexpr int kProtocolVersion = 1;
inline constexpr std::size_t kMaxFrameBytes = 8u * 1024u * 1024u;

// Listener -> plugin, first message.
struct Hello {
    int protocol = kProtocolVersion;
    std::string engine;
    std::string modelId;
    std::string listenerVersion;
    int sampleRate = 16000;
};
// Plugin -> listener: what the player can say now.
struct SetVocabulary {
    std::uint32_t generation = 0;
    std::vector<std::string> phrases;
};
// Plugin -> listener: listening mode and whether to listen at all (menus, pause, mute).
struct SetListening {
    bool pushToTalk = false;
    bool active = true;
    float vadSensitivity = 0.5f;
};
struct PushToTalk {
    bool down = false;
};
struct HypothesisText {
    std::string text;
    float confidence = 1.0f;
};
// Listener -> plugin: one utterance.
struct Utterance {
    std::uint32_t generation = 0;
    std::vector<HypothesisText> hypotheses;
    float audioSec = 0.0f;
    float latencyMs = 0.0f;  // end of speech to result
    float decodeMs = 0.0f;
    std::string source;      // "mic", "ptt", "clip"
};
// Listener -> plugin: mic level at 10 Hz while enabled.
struct Level {
    float rms = 0.0f;
    bool speech = false;
};
struct SetLevelMeter {
    bool enabled = false;
};
struct Heartbeat {
    std::uint32_t seq = 0;
};
struct Error {
    std::string code;
    std::string text;
};
struct Shutdown {
    std::string reason;
};
// Plugin -> listener (tests): decode a WAV file as if it came from the microphone.
struct InjectClip {
    std::string path;
};
// Plugin -> listener: record a pronunciation several times (the Teach button). takes 0 cancels.
struct TeachStart {
    std::string key;
    int takes = 3;
};
// Listener -> plugin: one take of a Teach heard (1-based), for on-screen feedback.
struct TeachTake {
    std::string key;
    int take = 1;
    int of = 3;
    std::string text;
};
struct TeachResult {
    std::string key;
    std::vector<std::string> transcripts;
    bool ok = true;
    std::string error;
};
struct ListDevices {};
struct Devices {
    std::vector<std::string> names;
    std::string current;
};
struct SetDevice {
    std::string name;  // empty: system default
};
// Listener -> plugin: Windows reports the microphone muted (a muted microphone sends only
// digital silence), or no longer muted (ok).
struct MicStatus {
    bool ok = true;
    std::string text;
};

using Message = std::variant<Hello, SetVocabulary, SetListening, PushToTalk, Utterance, Level, SetLevelMeter, Heartbeat,
                             Error, Shutdown, InjectClip, TeachStart, TeachResult, ListDevices, Devices, SetDevice, MicStatus,
                             TeachTake>;

[[nodiscard]] std::string_view TypeName(const Message& m);
[[nodiscard]] std::string ToJson(const Message& m);
[[nodiscard]] std::optional<Message> FromJson(std::string_view json, std::string* error = nullptr);

// Length-prefixed frame for the pipe.
[[nodiscard]] std::string Frame(const Message& m);

// Reassembles frames from a byte stream.
class FrameReader {
public:
    void Append(const char* data, std::size_t size);
    // Next complete message body, if any. Sets broken() on an oversized frame.
    [[nodiscard]] std::optional<std::string> Next();
    [[nodiscard]] bool Broken() const noexcept { return broken_; }

private:
    std::string buffer_;
    bool broken_ = false;
};

}  // namespace tvk::ipc
