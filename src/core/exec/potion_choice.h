// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/exec/game_adapter.h"
#include "core/model/settings.h"

namespace tvk {

// Picks which carried potion to drink for an effect. Strongest and weakest compare the
// effect's magnitude; "smallest that covers" picks the weakest potion whose magnitude covers
// what is missing (restore effects only), else the strongest.
[[nodiscard]] std::optional<std::size_t> ChoosePotion(const std::vector<PotionInfo>& potions, const std::string& effectKey,
                                                      PotionPolicy policy, float missing);

[[nodiscard]] const PotionEffect* FindEffect(const PotionInfo& potion, const std::string& effectKey);

}  // namespace tvk
