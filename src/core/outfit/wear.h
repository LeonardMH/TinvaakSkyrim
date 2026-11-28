// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/model/outfit.h"

namespace tvk::outfit {

struct WearPlan {
    std::uint32_t unequipMask = 0;           // armor slots to empty first
    std::vector<OutfitPiece> equipOrder;     // body, other armor, hands, ammo
};

// Pieces already worn are left alone. Covered slots are emptied first; with removeOthers,
// so is every other worn armor slot.
[[nodiscard]] WearPlan PlanWear(const Outfit& outfit, const std::vector<OutfitPiece>& worn);

// An outfit made of everything worn now.
[[nodiscard]] Outfit Capture(std::string id, std::string name, const std::vector<OutfitPiece>& worn);

// True when the worn piece is the outfit piece (same form; same copy if the piece names one).
[[nodiscard]] bool SamePiece(const OutfitPiece& wanted, const OutfitPiece& worn);

}  // namespace tvk::outfit
