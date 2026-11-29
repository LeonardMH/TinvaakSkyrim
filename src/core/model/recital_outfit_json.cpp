// SPDX-License-Identifier: MIT
// JSON for recitals and outfits. Field names follow the data model in docs/PLAN.md.
#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "core/model/outfit.h"
#include "core/model/recital.h"

namespace tvk {

namespace {

template <class E, std::size_t N>
E FromString(std::string_view s, const std::array<std::pair<E, std::string_view>, N>& table, E fallback)
{
    for (const auto& [value, name] : table) {
        if (name == s) {
            return value;
        }
    }
    return fallback;
}

template <class E, std::size_t N>
std::string_view ToStringT(E v, const std::array<std::pair<E, std::string_view>, N>& table)
{
    for (const auto& [value, name] : table) {
        if (value == v) {
            return name;
        }
    }
    return table[0].second;
}

constexpr std::array<std::pair<CastMode, std::string_view>, 2> kCastModes{ { { CastMode::Native, "native" }, { CastMode::Quick, "quick" } } };
constexpr std::array<std::pair<StepKind, std::string_view>, 3> kStepKinds{ { { StepKind::Cast, "cast" }, { StepKind::Consume, "consume" }, { StepKind::Outfit, "outfit" } } };
constexpr std::array<std::pair<UndoMethod, std::string_view>, 5> kUndo{ { { UndoMethod::Dispel, "dispel" }, { UndoMethod::Recast, "recast" }, { UndoMethod::RemoveSpell, "removeSpell" }, { UndoMethod::RestoreOutfit, "restoreOutfit" }, { UndoMethod::None, "none" } } };
constexpr std::array<std::pair<MagickaPolicy, std::string_view>, 3> kMagicka{ { { MagickaPolicy::Cancel, "cancel" }, { MagickaPolicy::CastWhatFits, "castWhatFits" }, { MagickaPolicy::WaitForRegen, "waitForRegen" } } };
constexpr std::array<std::pair<StaggerPolicy, std::string_view>, 2> kStagger{ { { StaggerPolicy::Pause, "pause" }, { StaggerPolicy::Cancel, "cancel" } } };
constexpr std::array<std::pair<StepOrder, std::string_view>, 2> kOrder{ { { StepOrder::AsRecorded, "asRecorded" }, { StepOrder::ShortestLast, "shortestLast" } } };
constexpr std::array<std::pair<PieceKind, std::string_view>, 6> kPieces{ { { PieceKind::Armor, "armor" }, { PieceKind::RightHand, "rightHand" }, { PieceKind::LeftHand, "leftHand" }, { PieceKind::Ammo, "ammo" }, { PieceKind::SpellRight, "spellRight" }, { PieceKind::SpellLeft, "spellLeft" } } };

std::string Str(const nlohmann::json& j, const char* key, std::string_view fallback = {})
{
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string(fallback);
}

std::vector<std::string> StrList(const nlohmann::json& j, const char* key)
{
    std::vector<std::string> out;
    if (auto it = j.find(key); it != j.end() && it->is_array()) {
        for (const auto& v : *it) {
            if (v.is_string()) {
                out.push_back(v.get<std::string>());
            }
        }
    }
    return out;
}

std::optional<FormRef> OptForm(const nlohmann::json& j, const char* key)
{
    auto it = j.find(key);
    if (it == j.end() || !it->is_object()) {
        return std::nullopt;
    }
    return it->get<FormRef>();
}

}  // namespace

std::string_view ToString(CastMode v) noexcept { return ToStringT(v, kCastModes); }
std::string_view ToString(StepKind v) noexcept { return ToStringT(v, kStepKinds); }
std::string_view ToString(UndoMethod v) noexcept { return ToStringT(v, kUndo); }
std::string_view ToString(MagickaPolicy v) noexcept { return ToStringT(v, kMagicka); }
std::string_view ToString(StaggerPolicy v) noexcept { return ToStringT(v, kStagger); }
std::string_view ToString(StepOrder v) noexcept { return ToStringT(v, kOrder); }
std::string_view ToString(PieceKind v) noexcept { return ToStringT(v, kPieces); }
PieceKind PieceKindFromString(std::string_view s) noexcept { return FromString(s, kPieces, PieceKind::Armor); }

UndoMethod DefaultUndo(StepKind kind, bool isAbility) noexcept
{
    switch (kind) {
    case StepKind::Cast: return isAbility ? UndoMethod::RemoveSpell : UndoMethod::Dispel;
    case StepKind::Consume: return UndoMethod::Dispel;
    case StepKind::Outfit: return UndoMethod::RestoreOutfit;
    }
    return UndoMethod::None;
}

void to_json(nlohmann::json& j, const RecitalStep& s)
{
    j = nlohmann::json{ { "kind", ToString(s.kind) } };
    if (s.kind == StepKind::Outfit) {
        j["outfit"] = s.outfit;
    } else {
        j["form"] = s.form;
        j["skipIfActiveSec"] = s.skipIfActiveSec;
    }
    j["undo"] = ToString(s.undo);
    if (!s.name.empty()) {
        j["name"] = s.name;
    }
}

void from_json(const nlohmann::json& j, RecitalStep& s)
{
    s.kind = FromString(Str(j, "kind", "cast"), kStepKinds, StepKind::Cast);
    s.form = j.contains("form") && j["form"].is_object() ? j["form"].get<FormRef>() : FormRef{};
    s.outfit = Str(j, "outfit");
    s.skipIfActiveSec = j.value("skipIfActiveSec", 0.0f);
    s.undo = FromString(Str(j, "undo"), kUndo, DefaultUndo(s.kind, false));
    s.name = Str(j, "name");
}

void to_json(nlohmann::json& j, const Recital& r)
{
    nlohmann::json equip = nullptr;
    if (r.afterRun.equip) {
        equip = nlohmann::json::object();
        if (r.afterRun.equip->left) equip["left"] = *r.afterRun.equip->left;
        if (r.afterRun.equip->right) equip["right"] = *r.afterRun.equip->right;
        if (r.afterRun.equip->voice) equip["voice"] = *r.afterRun.equip->voice;
    }
    j = nlohmann::json{
        { "id", r.id },
        { "name", r.name },
        { "aliases", r.aliases },
        { "steps", r.steps },
        { "castMode", ToString(r.castMode) },
        { "magickaPolicy", ToString(r.magickaPolicy) },
        { "afterRun", { { "restoreHands", r.afterRun.restoreHands }, { "equip", equip } } },
        { "onStagger", ToString(r.onStagger) },
        { "stepGapMs", r.stepGapMs },
        { "order", ToString(r.order) },
    };
}

void from_json(const nlohmann::json& j, Recital& r)
{
    r = Recital{};
    r.id = Str(j, "id");
    r.name = Str(j, "name");
    r.aliases = StrList(j, "aliases");
    if (auto it = j.find("steps"); it != j.end() && it->is_array()) {
        for (const auto& s : *it) {
            r.steps.push_back(s.get<RecitalStep>());
        }
    }
    r.castMode = FromString(Str(j, "castMode"), kCastModes, CastMode::Quick);
    r.magickaPolicy = FromString(Str(j, "magickaPolicy"), kMagicka, MagickaPolicy::CastWhatFits);
    if (auto it = j.find("afterRun"); it != j.end() && it->is_object()) {
        r.afterRun.restoreHands = it->value("restoreHands", true);
        if (auto eq = it->find("equip"); eq != it->end() && eq->is_object()) {
            Loadout l;
            l.left = OptForm(*eq, "left");
            l.right = OptForm(*eq, "right");
            l.voice = OptForm(*eq, "voice");
            r.afterRun.equip = l;
        }
    }
    r.onStagger = FromString(Str(j, "onStagger"), kStagger, StaggerPolicy::Pause);
    r.stepGapMs = j.value("stepGapMs", 350);
    r.order = FromString(Str(j, "order"), kOrder, StepOrder::AsRecorded);
}

void to_json(nlohmann::json& j, const OutfitPiece& p)
{
    j = nlohmann::json{ { "kind", ToString(p.kind) }, { "form", p.form }, { "slotMask", p.slotMask } };
    if (!p.fingerprint.empty()) j["fingerprint"] = p.fingerprint;
    if (!p.name.empty()) j["name"] = p.name;
}

void from_json(const nlohmann::json& j, OutfitPiece& p)
{
    p.kind = PieceKindFromString(Str(j, "kind", "armor"));
    p.form = j.contains("form") && j["form"].is_object() ? j["form"].get<FormRef>() : FormRef{};
    p.slotMask = j.value("slotMask", 0u);
    p.fingerprint = Str(j, "fingerprint");
    p.name = Str(j, "name");
}

void to_json(nlohmann::json& j, const Outfit& o)
{
    j = nlohmann::json{ { "id", o.id }, { "name", o.name }, { "aliases", o.aliases }, { "pieces", o.pieces }, { "removeOthers", o.removeOthers } };
}

void from_json(const nlohmann::json& j, Outfit& o)
{
    o = Outfit{};
    o.id = Str(j, "id");
    o.name = Str(j, "name");
    o.aliases = StrList(j, "aliases");
    if (auto it = j.find("pieces"); it != j.end() && it->is_array()) {
        for (const auto& p : *it) {
            o.pieces.push_back(p.get<OutfitPiece>());
        }
    }
    o.removeOthers = j.value("removeOthers", false);
}

}  // namespace tvk
