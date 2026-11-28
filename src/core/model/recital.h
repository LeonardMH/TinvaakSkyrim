// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/model/form_ref.h"

namespace tvk {

enum class CastMode : std::uint8_t { Native, Quick };
enum class StepKind : std::uint8_t { Cast, Consume, Outfit };
enum class UndoMethod : std::uint8_t { Dispel, Recast, RemoveSpell, RestoreOutfit, None };
enum class MagickaPolicy : std::uint8_t { Cancel, CastWhatFits, WaitForRegen };
enum class StaggerPolicy : std::uint8_t { Pause, Cancel };
enum class StepOrder : std::uint8_t { AsRecorded, ShortestLast };

[[nodiscard]] std::string_view ToString(CastMode v) noexcept;
[[nodiscard]] std::string_view ToString(StepKind v) noexcept;
[[nodiscard]] std::string_view ToString(UndoMethod v) noexcept;
[[nodiscard]] std::string_view ToString(MagickaPolicy v) noexcept;
[[nodiscard]] std::string_view ToString(StaggerPolicy v) noexcept;
[[nodiscard]] std::string_view ToString(StepOrder v) noexcept;

struct RecitalStep {
    StepKind kind = StepKind::Cast;
    FormRef form;          // cast, consume
    std::string outfit;    // outfit step: outfit id
    float skipIfActiveSec = 0.0f;  // skip when the effect is active with more than this left; 0 = always run
    UndoMethod undo = UndoMethod::Dispel;
    std::string name;      // display name when recorded, for the menu

    friend bool operator==(const RecitalStep&, const RecitalStep&) = default;
};

// What to wear in the hands after a run instead of restoring them.
struct Loadout {
    std::optional<FormRef> left;
    std::optional<FormRef> right;
    std::optional<FormRef> voice;
};

struct AfterRun {
    bool restoreHands = true;
    std::optional<Loadout> equip;
};

struct Recital {
    std::string id;
    std::string name;
    std::vector<std::string> aliases;
    std::vector<RecitalStep> steps;
    CastMode castMode = CastMode::Quick;
    MagickaPolicy magickaPolicy = MagickaPolicy::CastWhatFits;
    AfterRun afterRun;
    StaggerPolicy onStagger = StaggerPolicy::Pause;
    int stepGapMs = 350;
    StepOrder order = StepOrder::AsRecorded;
};

[[nodiscard]] UndoMethod DefaultUndo(StepKind kind, bool isAbility) noexcept;

void to_json(nlohmann::json& j, const RecitalStep& s);
void from_json(const nlohmann::json& j, RecitalStep& s);
void to_json(nlohmann::json& j, const Recital& r);
void from_json(const nlohmann::json& j, Recital& r);

}  // namespace tvk
