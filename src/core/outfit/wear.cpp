// SPDX-License-Identifier: MIT
#include "core/outfit/wear.h"

#include <algorithm>

namespace tvk::outfit {

namespace {

int OrderRank(const OutfitPiece& p)
{
    switch (p.kind) {
    case PieceKind::Armor: return (p.slotMask & kBodySlotMask) ? 0 : 1;
    case PieceKind::RightHand: return 2;
    case PieceKind::LeftHand: return 3;
    case PieceKind::SpellRight: return 4;
    case PieceKind::SpellLeft: return 5;
    case PieceKind::Ammo: return 6;
    }
    return 7;
}

}  // namespace

bool SamePiece(const OutfitPiece& wanted, const OutfitPiece& worn)
{
    if (wanted.kind != worn.kind || !(wanted.form == worn.form)) {
        return false;
    }
    return wanted.fingerprint.empty() || wanted.fingerprint == worn.fingerprint;
}

WearPlan PlanWear(const Outfit& outfit, const std::vector<OutfitPiece>& worn)
{
    WearPlan plan;
    for (const auto& piece : outfit.pieces) {
        const bool alreadyWorn = std::ranges::any_of(worn, [&](const OutfitPiece& w) { return SamePiece(piece, w); });
        if (alreadyWorn) {
            continue;
        }
        if (piece.kind == PieceKind::Armor) {
            plan.unequipMask |= piece.slotMask;
        }
        plan.equipOrder.push_back(piece);
    }
    if (outfit.removeOthers) {
        for (const auto& w : worn) {
            if (w.kind != PieceKind::Armor) {
                continue;
            }
            const bool inOutfit = std::ranges::any_of(outfit.pieces, [&](const OutfitPiece& p) { return SamePiece(p, w); });
            if (!inOutfit) {
                plan.unequipMask |= w.slotMask;
            }
        }
    }
    std::ranges::stable_sort(plan.equipOrder, [](const OutfitPiece& a, const OutfitPiece& b) { return OrderRank(a) < OrderRank(b); });
    return plan;
}

Outfit Capture(std::string id, std::string name, const std::vector<OutfitPiece>& worn)
{
    Outfit o;
    o.id = std::move(id);
    o.name = std::move(name);
    o.pieces = worn;
    std::ranges::stable_sort(o.pieces, [](const OutfitPiece& a, const OutfitPiece& b) { return OrderRank(a) < OrderRank(b); });
    return o;
}

}  // namespace tvk::outfit
