// SPDX-License-Identifier: MIT
#include "core/exec/potion_choice.h"

namespace tvk {

const PotionEffect* FindEffect(const PotionInfo& potion, const std::string& effectKey)
{
    for (const auto& e : potion.effects) {
        if (e.key == effectKey) {
            return &e;
        }
    }
    return nullptr;
}

std::optional<std::size_t> ChoosePotion(const std::vector<PotionInfo>& potions, const std::string& effectKey,
                                        PotionPolicy policy, float missing)
{
    std::optional<std::size_t> strongest, weakest, covering;
    float strongestMag = -1.0f, weakestMag = 1e30f, coveringMag = 1e30f;
    bool isRestore = false;
    for (std::size_t i = 0; i < potions.size(); ++i) {
        if (potions[i].count <= 0) {
            continue;
        }
        const auto* e = FindEffect(potions[i], effectKey);
        if (!e) {
            continue;
        }
        isRestore = isRestore || !e->actorValue.empty();
        // Ties go to the potion with fewer other effects, then the cheaper one.
        auto better = [&](std::optional<std::size_t> cur) {
            if (!cur) return true;
            const auto& c = potions[*cur];
            if (potions[i].effects.size() != c.effects.size()) return potions[i].effects.size() < c.effects.size();
            return potions[i].value < c.value;
        };
        if (e->magnitude > strongestMag || (e->magnitude == strongestMag && better(strongest))) {
            strongestMag = e->magnitude;
            strongest = i;
        }
        if (e->magnitude < weakestMag || (e->magnitude == weakestMag && better(weakest))) {
            weakestMag = e->magnitude;
            weakest = i;
        }
        if (e->magnitude >= missing && (e->magnitude < coveringMag || (e->magnitude == coveringMag && better(covering)))) {
            coveringMag = e->magnitude;
            covering = i;
        }
    }
    switch (policy) {
    case PotionPolicy::Strongest: return strongest;
    case PotionPolicy::Weakest: return weakest;
    case PotionPolicy::SmallestThatCovers:
        if (!isRestore) return strongest;
        return covering ? covering : strongest;
    }
    return strongest;
}

}  // namespace tvk
