// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/grammar/command_words.h"
#include "core/model/form_ref.h"
#include "core/model/recital.h"

namespace tvk {

enum class ListenMode : std::uint8_t { OpenMic, PushToTalk };
enum class EquipStyle : std::uint8_t { Vanilla, AlwaysRight, AlwaysLeft };
enum class PotionPolicy : std::uint8_t { Strongest, Weakest, SmallestThatCovers };
enum class InputDevice : std::uint8_t { None, Keyboard, Mouse, Gamepad, VrLeft, VrRight };

[[nodiscard]] std::string_view ToString(ListenMode v) noexcept;
[[nodiscard]] std::string_view ToString(EquipStyle v) noexcept;
[[nodiscard]] std::string_view ToString(PotionPolicy v) noexcept;
[[nodiscard]] std::string_view ToString(InputDevice v) noexcept;

// A key, mouse button, gamepad button or VR controller button. Unbound by default.
struct Binding {
    InputDevice device = InputDevice::None;
    std::uint32_t code = 0;

    [[nodiscard]] bool Bound() const noexcept { return device != InputDevice::None; }
    friend bool operator==(const Binding&, const Binding&) = default;
};

struct BalanceSettings {
    float voiceCostMult = 1.0f;
    float recitalCostMult = 1.0f;
    float cooldownSec = 0.0f;
    bool quickCastXp = true;
};

struct LoreUnlockSettings {
    bool enabled = false;
    bool wordOfPower = true;          // unlocked once any Word of Power is learned
    std::vector<FormRef> books;       // or once one of these books is read
};

struct FollowerSettings {
    float range = 4000.0f;
    bool allowHostile = false;
    std::map<std::string, std::vector<std::string>> nicknames;  // follower key -> nicknames
};

enum class HudAlign : std::uint8_t { Left, Center, Right };

// One overlay element. Position and size apply to the Menu Framework overlay only; game
// notifications (VR, or no Menu Framework) are placed by the game.
struct HudElement {
    bool show = true;
    float x = 0.97f;     // where the text lines up (its left edge, center or right edge, per align), as a fraction of screen width
    float y = 0.06f;     // top, as a fraction of screen height
    float scale = 1.0f;  // text size relative to the menu font
    HudAlign align = HudAlign::Right;
};

struct HudSettings {
    HudElement indicator{ true, 0.97f, 0.06f, 1.0f };  // listening / muted / paused
    HudElement line{ true, 0.97f, 0.09f, 1.0f };       // what was heard and done
    float fadeSec = 2.0f;                              // how long the result line stays
};

// Spells kept up by recasting them before they run out ("maintain <spell>"). Which spells is
// per character, in the co-save; how is here.
struct MaintainSettings {
    bool enabled = true;
    bool inCombat = false;                 // off: only recast out of combat
    bool whileSneaking = false;            // off: a cast makes noise, so wait until you stand up
    float refreshSec = 10.0f;              // recast when this little is left (a quarter of the duration for short spells)
    CastMode castMode = CastMode::Native;  // native: the hand animation, with perks and dual casting
};

struct DevSettings {
    bool testMode = false;
    std::string testScript;   // tests/game/<name>.json
    std::string testSave;     // save name to load (empty: build the fixture)
    // How long the shout control is held for two and three words (spike S3 calibrates these).
    float shoutHold2Sec = 0.55f;
    float shoutHold3Sec = 1.25f;
    // Fire shouts by feeding the shout control from the player update hook (the real shout, with
    // its animation). Off, or without the hook: cast the word-count spell instead (spike S3).
    bool shoutViaInput = true;
};

// Every setting, independent of any UI, so the ImGui pages and a future VR front end edit the same model.
struct Settings {
    static constexpr int kSchema = 2;

    bool voiceEnabled = true;
    ListenMode mode = ListenMode::OpenMic;
    Binding pushToTalk;
    bool pushToTalkToggle = false;  // the key turns listening on and off instead of being held
    Binding mute;
    std::string micDevice;          // empty: system default
    float vadSensitivity = 0.5f;    // 0..1, higher hears quieter speech
    float acceptThreshold = 0.74f;
    float margin = 0.06f;
    EquipStyle equipStyle = EquipStyle::Vanilla;
    CastMode singleCastMode = CastMode::Native;
    CastMode recitalCastMode = CastMode::Quick;
    PotionPolicy potionPolicy = PotionPolicy::SmallestThatCovers;
    CommandWords words;
    bool shoutEnglishWords = true;  // shouts also by the English meaning of their words ("force balance push")
    MaintainSettings maintain;
    BalanceSettings balance;
    LoreUnlockSettings lore;
    FollowerSettings followers;
    HudSettings hud;
    std::set<std::string> excluded;  // vocabulary keys not listened for
    std::string modelId = "sherpa-onnx-zipformer-small-en-2023-06-26";
    int inferenceThreads = 2;
    DevSettings dev;
};

void to_json(nlohmann::json& j, const Binding& b);
void from_json(const nlohmann::json& j, Binding& b);
void to_json(nlohmann::json& j, const Settings& s);
// Lenient: missing or bad fields keep their defaults; older schemas are migrated.
void from_json(const nlohmann::json& j, Settings& s);

// Migrates a settings document to the current schema in place. Returns the schema it started at.
int MigrateSettings(nlohmann::json& j);

}  // namespace tvk
