// SPDX-License-Identifier: MIT
// Small game helpers shared by the plugin. Every function null-checks and never throws.
#pragma once

#include "core/exec/game_adapter.h"
#include "core/model/form_ref.h"

namespace tvk::plugin {

// Plugin file + local ID for a form loaded from a plugin (ESL-aware). Invalid for runtime forms.
[[nodiscard]] FormRef ToRef(const RE::TESForm* form);
[[nodiscard]] RE::TESForm* Lookup(const FormRef& ref);
template <class T>
[[nodiscard]] T* LookupAs(const FormRef& ref)
{
    auto* form = Lookup(ref);
    return form ? form->As<T>() : nullptr;
}

[[nodiscard]] RE::PlayerCharacter* Player();
// The actor base's own spells and shouts, or null. Never use TESNPC::GetSpellList(): it creates
// the list when the base has none, changing engine data from what should be a read.
[[nodiscard]] const RE::TESSpellList::SpellData* BaseSpellList(RE::Actor* actor);
[[nodiscard]] std::string NameOf(const RE::TESForm* form);

[[nodiscard]] RE::BGSEquipSlot* RightHandSlot();
[[nodiscard]] RE::BGSEquipSlot* LeftHandSlot();
[[nodiscard]] RE::BGSEquipSlot* VoiceSlot();
[[nodiscard]] RE::BGSEquipSlot* HandSlot(Hand hand);

// Actor value of the player (0 when the player isn't loaded).
[[nodiscard]] float PlayerAV(RE::ActorValue av);
[[nodiscard]] float PlayerMaxAV(RE::ActorValue av);

// Runs fn on the game thread (SKSE task interface). Exceptions are caught and logged.
void RunOnGameThread(std::function<void()> fn);


// Copy fingerprint of an inventory copy: custom name, enchantment, temper.
[[nodiscard]] std::string Fingerprint(RE::TESBoundObject* object, RE::ExtraDataList* extra);

}  // namespace tvk::plugin
