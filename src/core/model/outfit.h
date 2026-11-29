// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/model/form_ref.h"

namespace tvk {

enum class PieceKind : std::uint8_t { Armor, RightHand, LeftHand, Ammo, SpellRight, SpellLeft };

[[nodiscard]] std::string_view ToString(PieceKind k) noexcept;
[[nodiscard]] PieceKind PieceKindFromString(std::string_view s) noexcept;

// One worn piece. The fingerprint tells copies apart (enchantment, temper, custom name);
// it is built by the game adapter and empty means "any copy".
struct OutfitPiece {
    PieceKind kind = PieceKind::Armor;
    FormRef form;
    std::uint32_t slotMask = 0;  // biped slots, armor only
    std::string fingerprint;
    std::string name;            // display name when saved, for the menu

    friend bool operator==(const OutfitPiece&, const OutfitPiece&) = default;
};

struct Outfit {
    std::string id;
    std::string name;
    std::vector<std::string> aliases;
    std::vector<OutfitPiece> pieces;
    bool removeOthers = false;  // also empty armor slots the outfit doesn't cover
};

// Body slot (biped slot 32).
inline constexpr std::uint32_t kBodySlotMask = 1u << 2;

void to_json(nlohmann::json& j, const OutfitPiece& p);
void from_json(const nlohmann::json& j, OutfitPiece& p);
void to_json(nlohmann::json& j, const Outfit& o);
void from_json(const nlohmann::json& j, Outfit& o);

}  // namespace tvk
