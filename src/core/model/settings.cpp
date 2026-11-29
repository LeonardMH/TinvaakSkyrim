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
constexpr Table<HudAlign, 3> kAligns{ { { HudAlign::Right, "right" }, { HudAlign::Left, "left" }, { HudAlign::Center, "center" } } };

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

namespace {

nlohmann::json ElementJson(const HudElement& e)
{
    return { { "show", e.show }, { "x", e.x }, { "y", e.y }, { "scale", e.scale }, { "align", Name(e.align, kAligns) } };
}

void ReadElement(const nlohmann::json& hud, const char* key, HudElement& e)
{
    auto it = hud.find(key);
    if (it == hud.end() || !it->is_object()) return;
    Get(*it, "show", e.show);
    Get(*it, "x", e.x);
    Get(*it, "y", e.y);
    Get(*it, "scale", e.scale);
    e.align = Parse(*it, "align", kAligns, e.align);
    e.x = std::clamp(e.x, 0.0f, 1.0f);
    e.y = std::clamp(e.y, 0.0f, 0.98f);
    e.scale = std::clamp(e.scale, 0.5f, 3.0f);
}

// Schema 1 had one position for both HUD elements: the indicator at (x, y) and the result line
// one text row below it.
void MigrateHud1To2(nlohmann::json& j)
{
    auto it = j.find("hud");
    if (it == j.end() || !it->is_object()) return;
    auto& hud = *it;
    HudSettings d;
    float x = d.indicator.x;
    float y = d.indicator.y;
    Get(hud, "x", x);
    Get(hud, "y", y);
    HudElement indicator{ d.indicator.show, x, y, 1.0f };
    HudElement line{ d.line.show, x, y + (d.line.y - d.indicator.y), 1.0f };
    Get(hud, "showIndicator", indicator.show);
    Get(hud, "showLine", line.show);
    nlohmann::json out = { { "indicator", ElementJson(indicator) }, { "line", ElementJson(line) } };
    if (auto f = hud.find("fadeSec"); f != hud.end()) out["fadeSec"] = *f;
    hud = std::move(out);
}

}  // namespace

int MigrateSettings(nlohmann::json& j)
{
    const int from = j.is_object() ? j.value("schema", 1) : 1;
    // Each step moves the file up one schema.
    if (j.is_object()) {
        if (from < 2) MigrateHud1To2(j);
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
        { "pushToTalkToggle", s.pushToTalkToggle },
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
        { "shoutEnglishWords", s.shoutEnglishWords },
        { "maintain",
          { { "enabled", s.maintain.enabled },
            { "inCombat", s.maintain.inCombat },
            { "whileSneaking", s.maintain.whileSneaking },
            { "refreshSec", s.maintain.refreshSec },
            { "castMode", Name(s.maintain.castMode, kCast) } } },
        { "balance",
          { { "voiceCostMult", s.balance.voiceCostMult },
            { "recitalCostMult", s.balance.recitalCostMult },
            { "cooldownSec", s.balance.cooldownSec },
            { "quickCastXp", s.balance.quickCastXp } } },
        { "loreUnlock", { { "enabled", s.lore.enabled }, { "wordOfPower", s.lore.wordOfPower }, { "books", books } } },
        { "followers",
          { { "range", s.followers.range }, { "allowHostile", s.followers.allowHostile }, { "nicknames", s.followers.nicknames } } },
        { "hud",
          { { "indicator", ElementJson(s.hud.indicator) },
            { "line", ElementJson(s.hud.line) },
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
    Get(j, "pushToTalkToggle", s.pushToTalkToggle);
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
    Get(j, "shoutEnglishWords", s.shoutEnglishWords);
    if (auto it = j.find("maintain"); it != j.end() && it->is_object()) {
        Get(*it, "enabled", s.maintain.enabled);
        Get(*it, "inCombat", s.maintain.inCombat);
        Get(*it, "whileSneaking", s.maintain.whileSneaking);
        Get(*it, "refreshSec", s.maintain.refreshSec);
        s.maintain.castMode = Parse(*it, "castMode", kCast, s.maintain.castMode);
    }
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
        ReadElement(*it, "indicator", s.hud.indicator);
        ReadElement(*it, "line", s.hud.line);
        Get(*it, "fadeSec", s.hud.fadeSec);
        s.hud.fadeSec = std::clamp(s.hud.fadeSec, 0.5f, 30.0f);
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
    s.maintain.refreshSec = std::clamp(s.maintain.refreshSec, 1.0f, 120.0f);
}

}  // namespace tvk
