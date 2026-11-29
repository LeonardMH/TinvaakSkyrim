// SPDX-License-Identifier: MIT
#include "shared/ipc/messages.h"

#include <nlohmann/json.hpp>

namespace tvk::ipc {

using nlohmann::json;

namespace {

template <class T>
T Get(const json& j, const char* key, T fallback)
{
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return fallback;
    try {
        return it->get<T>();
    } catch (const json::exception&) {
        return fallback;
    }
}

json Encode(const Hello& m) { return { { "protocol", m.protocol }, { "engine", m.engine }, { "modelId", m.modelId }, { "listenerVersion", m.listenerVersion }, { "sampleRate", m.sampleRate } }; }
json Encode(const SetVocabulary& m) { return { { "generation", m.generation }, { "phrases", m.phrases } }; }
json Encode(const SetListening& m) { return { { "pushToTalk", m.pushToTalk }, { "active", m.active }, { "vadSensitivity", m.vadSensitivity } }; }
json Encode(const PushToTalk& m) { return { { "down", m.down } }; }
json Encode(const Utterance& m)
{
    json hyps = json::array();
    for (const auto& h : m.hypotheses) hyps.push_back({ { "text", h.text }, { "confidence", h.confidence } });
    return { { "generation", m.generation }, { "hypotheses", hyps }, { "audioSec", m.audioSec }, { "latencyMs", m.latencyMs }, { "decodeMs", m.decodeMs }, { "source", m.source } };
}
json Encode(const Level& m) { return { { "rms", m.rms }, { "speech", m.speech } }; }
json Encode(const SetLevelMeter& m) { return { { "enabled", m.enabled } }; }
json Encode(const Heartbeat& m) { return { { "seq", m.seq } }; }
json Encode(const Error& m) { return { { "code", m.code }, { "text", m.text } }; }
json Encode(const Shutdown& m) { return { { "reason", m.reason } }; }
json Encode(const InjectClip& m) { return { { "path", m.path } }; }
json Encode(const TeachStart& m) { return { { "key", m.key }, { "takes", m.takes } }; }
json Encode(const TeachResult& m) { return { { "key", m.key }, { "transcripts", m.transcripts }, { "ok", m.ok }, { "error", m.error } }; }
json Encode(const ListDevices&) { return json::object(); }
json Encode(const Devices& m) { return { { "names", m.names }, { "current", m.current } }; }
json Encode(const SetDevice& m) { return { { "name", m.name } }; }
json Encode(const MicStatus& m) { return { { "ok", m.ok }, { "text", m.text } }; }
json Encode(const TeachTake& m) { return { { "key", m.key }, { "take", m.take }, { "of", m.of }, { "text", m.text } }; }

struct NameVisitor {
    std::string_view operator()(const Hello&) const { return "Hello"; }
    std::string_view operator()(const SetVocabulary&) const { return "SetVocabulary"; }
    std::string_view operator()(const SetListening&) const { return "SetListening"; }
    std::string_view operator()(const PushToTalk&) const { return "PushToTalk"; }
    std::string_view operator()(const Utterance&) const { return "Utterance"; }
    std::string_view operator()(const Level&) const { return "Level"; }
    std::string_view operator()(const SetLevelMeter&) const { return "SetLevelMeter"; }
    std::string_view operator()(const Heartbeat&) const { return "Heartbeat"; }
    std::string_view operator()(const Error&) const { return "Error"; }
    std::string_view operator()(const Shutdown&) const { return "Shutdown"; }
    std::string_view operator()(const InjectClip&) const { return "InjectClip"; }
    std::string_view operator()(const TeachStart&) const { return "TeachStart"; }
    std::string_view operator()(const TeachResult&) const { return "TeachResult"; }
    std::string_view operator()(const ListDevices&) const { return "ListDevices"; }
    std::string_view operator()(const Devices&) const { return "Devices"; }
    std::string_view operator()(const SetDevice&) const { return "SetDevice"; }
    std::string_view operator()(const MicStatus&) const { return "MicStatus"; }
    std::string_view operator()(const TeachTake&) const { return "TeachTake"; }
};

}  // namespace

std::string_view TypeName(const Message& m) { return std::visit(NameVisitor{}, m); }

std::string ToJson(const Message& m)
{
    json j = std::visit([](const auto& v) { return Encode(v); }, m);
    j["type"] = std::string(TypeName(m));
    return j.dump();
}

std::optional<Message> FromJson(std::string_view text, std::string* error)
{
    json j;
    try {
        j = json::parse(text);
    } catch (const json::exception& e) {
        if (error) *error = e.what();
        return std::nullopt;
    }
    if (!j.is_object()) {
        if (error) *error = "not an object";
        return std::nullopt;
    }
    const auto type = Get<std::string>(j, "type", "");
    if (type == "Hello") return Hello{ Get(j, "protocol", 0), Get<std::string>(j, "engine", ""), Get<std::string>(j, "modelId", ""), Get<std::string>(j, "listenerVersion", ""), Get(j, "sampleRate", 16000) };
    if (type == "SetVocabulary") return SetVocabulary{ Get<std::uint32_t>(j, "generation", 0), Get<std::vector<std::string>>(j, "phrases", {}) };
    if (type == "SetListening") return SetListening{ Get(j, "pushToTalk", false), Get(j, "active", true), Get(j, "vadSensitivity", 0.5f) };
    if (type == "PushToTalk") return PushToTalk{ Get(j, "down", false) };
    if (type == "Utterance") {
        Utterance u;
        u.generation = Get<std::uint32_t>(j, "generation", 0);
        if (auto it = j.find("hypotheses"); it != j.end() && it->is_array()) {
            for (const auto& h : *it) {
                if (h.is_object()) u.hypotheses.push_back({ Get<std::string>(h, "text", ""), Get(h, "confidence", 1.0f) });
            }
        }
        u.audioSec = Get(j, "audioSec", 0.0f);
        u.latencyMs = Get(j, "latencyMs", 0.0f);
        u.decodeMs = Get(j, "decodeMs", 0.0f);
        u.source = Get<std::string>(j, "source", "");
        return u;
    }
    if (type == "Level") return Level{ Get(j, "rms", 0.0f), Get(j, "speech", false) };
    if (type == "SetLevelMeter") return SetLevelMeter{ Get(j, "enabled", false) };
    if (type == "Heartbeat") return Heartbeat{ Get<std::uint32_t>(j, "seq", 0) };
    if (type == "Error") return Error{ Get<std::string>(j, "code", ""), Get<std::string>(j, "text", "") };
    if (type == "Shutdown") return Shutdown{ Get<std::string>(j, "reason", "") };
    if (type == "InjectClip") return InjectClip{ Get<std::string>(j, "path", "") };
    if (type == "TeachStart") return TeachStart{ Get<std::string>(j, "key", ""), Get(j, "takes", 3) };
    if (type == "TeachResult") return TeachResult{ Get<std::string>(j, "key", ""), Get<std::vector<std::string>>(j, "transcripts", {}), Get(j, "ok", true), Get<std::string>(j, "error", "") };
    if (type == "ListDevices") return ListDevices{};
    if (type == "Devices") return Devices{ Get<std::vector<std::string>>(j, "names", {}), Get<std::string>(j, "current", "") };
    if (type == "SetDevice") return SetDevice{ Get<std::string>(j, "name", "") };
    if (type == "MicStatus") return MicStatus{ Get(j, "ok", true), Get<std::string>(j, "text", "") };
    if (type == "TeachTake") return TeachTake{ Get<std::string>(j, "key", ""), Get(j, "take", 1), Get(j, "of", 3), Get<std::string>(j, "text", "") };
    if (error) *error = "unknown message type '" + type + "'";
    return std::nullopt;
}

std::string Frame(const Message& m)
{
    const auto body = ToJson(m);
    const auto n = static_cast<std::uint32_t>(body.size());
    std::string out;
    out.reserve(4 + body.size());
    out.push_back(static_cast<char>(n & 0xFF));
    out.push_back(static_cast<char>((n >> 8) & 0xFF));
    out.push_back(static_cast<char>((n >> 16) & 0xFF));
    out.push_back(static_cast<char>((n >> 24) & 0xFF));
    out += body;
    return out;
}

void FrameReader::Append(const char* data, std::size_t size) { buffer_.append(data, size); }

std::optional<std::string> FrameReader::Next()
{
    if (broken_ || buffer_.size() < 4) {
        return std::nullopt;
    }
    const auto b = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(buffer_[i])); };
    const std::uint32_t n = b(0) | (b(1) << 8) | (b(2) << 16) | (b(3) << 24);
    if (n > kMaxFrameBytes) {
        broken_ = true;
        return std::nullopt;
    }
    if (buffer_.size() < 4 + static_cast<std::size_t>(n)) {
        return std::nullopt;
    }
    std::string body = buffer_.substr(4, n);
    buffer_.erase(0, 4 + static_cast<std::size_t>(n));
    return body;
}

}  // namespace tvk::ipc
