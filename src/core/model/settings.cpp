// SPDX-License-Identifier: MIT
#include "core/model/settings.h"

#include <algorithm>
#include <array>
#include <utility>

#include <nlohmann/json.hpp>

namespace tvk {

namespace {

template <class E, std::size_t N>
using Table = std::array<std::pair<E, std::string_view>, N>;

constexpr Table<ListenMode, 2> kModes{ { { ListenMode::OpenMic, "openMic" }, { ListenMode::PushToTalk, "pushToTalk" } } };
constexpr Table<EquipStyle, 3> kStyles{ { { EquipStyle::Vanilla, "vanilla" }, { EquipStyle::AlwaysRight, "alwaysRight" }, { EquipStyle::AlwaysLeft, "alwaysLeft" } } };
constexpr Table<PotionPolicy, 3> kPotions{ { { PotionPolicy::Strongest, "strongest" }, { PotionPolicy::Weakest, "weakest" }, { PotionPolicy::SmallestThatCovers, "smallestThatCovers" } } };
constexpr Table<InputDevice, 6> kDevices{ { { InputDevice::None, "none" }, { InputDevice::Keyboard, "keyboard" }, { InputDevice::Mouse, "mouse" }, { InputDevice::Gamepad, "gamepad" }, { InputDevice::VrLeft, "vrLeft" }, { InputDevice::VrRight, "vrRight" } } };
constexpr Table<CastMode, 2> kCast{ { { CastMode::Native, "native" }, { CastMode::Quick, "quick" } } };

template <class E, std::size_t N>
std::string_view Name(E v, const Table<E, N>& t)
{
    for (auto& [value, name] : t) {
        if (value == v) return name;
    }
    return t[0].second;
}

template <class E, std::size_t N>
E Parse(const nlohmann::json& j, const char* key, const Table<E, N>& t, E fallback)
{
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return fallback;
    const auto s = it->get<std::string>();
    for (auto& [value, name] : t) {
        if (name == s) return value;
    }
    return fallback;
}

template <class T>
void Get(const nlohmann::json& j, const char* key, T& out)
{
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return;
    try {
        out = it->get<T>();
    } catch (const nlohmann::json::exception&) {
        // keep the default
    }
}

}  // namespace

std::string_view ToString(ListenMode v) noexcept { return Name(v, kModes); }
std::string_view ToString(EquipStyle v) noexcept { return Name(v, kStyles); }
std::string_view ToString(PotionPolicy v) noexcept { return Name(v, kPotions); }
std::string_view ToString(InputDevice v) noexcept { return Name(v, kDevices); }

void to_json(nlohmann::json& j, const Binding& b) { j = nlohmann::json{ { "device", Name(b.device, kDevices) }, { "code", b.code } }; }

void from_json(const nlohmann::json& j, Binding& b)
{
    b = Binding{};
    if (!j.is_object()) return;
    b.device = Parse(j, "device", kDevices, InputDevice::None);
    Get(j, "code", b.code);
}

int MigrateSettings(nlohmann::json& j)
{
    const int from = j.is_object() ? j.value("schema", 1) : 1;
    // Schema 1 is the first; later migrations go here, each bumping "schema" by one.
    if (j.is_object()) {
        j["schema"] = Settings::kSchema;
    }
    return from;
}

void to_json(nlohmann::json& j, const Settings& s)
{
    nlohmann::json books = nlohmann::json::array();
    for (const auto& b : s.lore.books) books.push_back(b);
    j = nlohmann::json{
        { "schema", Settings::kSchema },
        { "voiceEnabled", s.voiceEnabled },
        { "mode", Name(s.mode, kModes) },
        { "pushToTalk", s.pushToTalk },
        { "mute", s.mute },
        { "micDevice", s.micDevice },
        { "vadSensitivity", s.vadSensitivity },
        { "acceptThreshold", s.acceptThreshold },
        { "margin", s.margin },
        { "equipStyle", Name(s.equipStyle, kStyles) },
        { "singleCastMode", Name(s.singleCastMode, kCast) },
        { "recitalCastMode", Name(s.recitalCastMode, kCast) },
        { "potionPolicy", Name(s.potionPolicy, kPotions) },
        { "commandWords", s.words },
        { "balance",
          { { "voiceCostMult", s.balance.voiceCostMult },
            { "recitalCostMult", s.balance.recitalCostMult },
            { "cooldownSec", s.balance.cooldownSec },
            { "quickCastXp", s.balance.quickCastXp } } },
        { "loreUnlock", { { "enabled", s.lore.enabled }, { "wordOfPower", s.lore.wordOfPower }, { "books", books } } },
        { "followers",
          { { "range", s.followers.range }, { "allowHostile", s.followers.allowHostile }, { "nicknames", s.followers.nicknames } } },
        { "hud",
          { { "showLine", s.hud.showLine },
            { "showIndicator", s.hud.showIndicator },
            { "x", s.hud.x },
            { "y", s.hud.y },
            { "fadeSec", s.hud.fadeSec } } },
        { "excluded", s.excluded },
        { "modelId", s.modelId },
        { "inferenceThreads", s.inferenceThreads },
        { "dev",
          { { "testMode", s.dev.testMode },
            { "testScript", s.dev.testScript },
            { "testSave", s.dev.testSave },
            { "shoutHold2Sec", s.dev.shoutHold2Sec },
            { "shoutHold3Sec", s.dev.shoutHold3Sec },
            { "shoutViaInput", s.dev.shoutViaInput } } },
    };
}

void from_json(const nlohmann::json& in, Settings& s)
{
    s = Settings{};
    if (!in.is_object()) return;
    nlohmann::json j = in;
    MigrateSettings(j);

    Get(j, "voiceEnabled", s.voiceEnabled);
    s.mode = Parse(j, "mode", kModes, s.mode);
    if (j.contains("pushToTalk")) s.pushToTalk = j["pushToTalk"].get<Binding>();
    if (j.contains("mute")) s.mute = j["mute"].get<Binding>();
    Get(j, "micDevice", s.micDevice);
    Get(j, "vadSensitivity", s.vadSensitivity);
    Get(j, "acceptThreshold", s.acceptThreshold);
    Get(j, "margin", s.margin);
    s.equipStyle = Parse(j, "equipStyle", kStyles, s.equipStyle);
    s.singleCastMode = Parse(j, "singleCastMode", kCast, s.singleCastMode);
    s.recitalCastMode = Parse(j, "recitalCastMode", kCast, s.recitalCastMode);
    s.potionPolicy = Parse(j, "potionPolicy", kPotions, s.potionPolicy);
    if (auto it = j.find("commandWords"); it != j.end()) s.words = it->get<CommandWords>();
    if (auto it = j.find("balance"); it != j.end() && it->is_object()) {
        Get(*it, "voiceCostMult", s.balance.voiceCostMult);
        Get(*it, "recitalCostMult", s.balance.recitalCostMult);
        Get(*it, "cooldownSec", s.balance.cooldownSec);
        Get(*it, "quickCastXp", s.balance.quickCastXp);
    }
    if (auto it = j.find("loreUnlock"); it != j.end() && it->is_object()) {
        Get(*it, "enabled", s.lore.enabled);
        Get(*it, "wordOfPower", s.lore.wordOfPower);
        if (auto b = it->find("books"); b != it->end() && b->is_array()) {
            for (const auto& f : *b) {
                if (f.is_object()) s.lore.books.push_back(f.get<FormRef>());
            }
        }
    }
    if (auto it = j.find("followers"); it != j.end() && it->is_object()) {
        Get(*it, "range", s.followers.range);
        Get(*it, "allowHostile", s.followers.allowHostile);
        Get(*it, "nicknames", s.followers.nicknames);
    }
    if (auto it = j.find("hud"); it != j.end() && it->is_object()) {
        Get(*it, "showLine", s.hud.showLine);
        Get(*it, "showIndicator", s.hud.showIndicator);
        Get(*it, "x", s.hud.x);
        Get(*it, "y", s.hud.y);
        Get(*it, "fadeSec", s.hud.fadeSec);
    }
    Get(j, "excluded", s.excluded);
    Get(j, "modelId", s.modelId);
    Get(j, "inferenceThreads", s.inferenceThreads);
    if (auto it = j.find("dev"); it != j.end() && it->is_object()) {
        Get(*it, "testMode", s.dev.testMode);
        Get(*it, "testScript", s.dev.testScript);
        Get(*it, "testSave", s.dev.testSave);
        Get(*it, "shoutHold2Sec", s.dev.shoutHold2Sec);
        Get(*it, "shoutHold3Sec", s.dev.shoutHold3Sec);
        Get(*it, "shoutViaInput", s.dev.shoutViaInput);
    }
    // Clamp what a hand-edited file could break.
    s.vadSensitivity = std::clamp(s.vadSensitivity, 0.0f, 1.0f);
    s.acceptThreshold = std::clamp(s.acceptThreshold, 0.3f, 0.99f);
    s.margin = std::clamp(s.margin, 0.0f, 0.5f);
    s.inferenceThreads = std::clamp(s.inferenceThreads, 1, 8);
    s.balance.voiceCostMult = std::clamp(s.balance.voiceCostMult, 0.0f, 10.0f);
    s.balance.recitalCostMult = std::clamp(s.balance.recitalCostMult, 0.0f, 10.0f);
    s.balance.cooldownSec = std::clamp(s.balance.cooldownSec, 0.0f, 600.0f);
    s.followers.range = std::clamp(s.followers.range, 100.0f, 100000.0f);
}

}  // namespace tvk
