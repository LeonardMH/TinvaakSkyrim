// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <memory>

#include "core/exec/executor.h"
#include "core/model/settings.h"
#include "core/vocab/vocabulary.h"
#include "plugin/re_adapter.h"

namespace tvk::plugin {

// What the player can say right now: known spells, powers and shouts (with the Dovahzul words
// unlocked), carried items, saved outfits and recitals, and followers in range. Game thread.
[[nodiscard]] std::shared_ptr<Vocabulary> BuildVocabulary(GameAdapter& game, const Settings& settings,
                                                          const CharacterData& data, const AliasTable& aliases,
                                                          std::uint32_t generation);

// A cheap fingerprint of the inputs above, to rebuild only when something changed.
[[nodiscard]] std::uint64_t VocabularySignature(GameAdapter& game, const Settings& settings, const CharacterData& data,
                                                const AliasTable& aliases);

}  // namespace tvk::plugin
