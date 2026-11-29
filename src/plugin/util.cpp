// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/util.h"

namespace tvk::plugin {

FormRef ToRef(const RE::TESForm* form)
{
    if (!form) return {};
    const auto* file = form->GetFile(0);
    if (!file) return {};
    return FormRef{ std::string(file->GetFilename()), form->GetLocalFormID() };
}

RE::TESForm* Lookup(const FormRef& ref)
{
    if (!ref.Valid()) return nullptr;
    auto* dh = RE::TESDataHandler::GetSingleton();
    if (!dh) return nullptr;
    return dh->LookupForm(ref.id, ref.plugin);
}

RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

const RE::TESSpellList::SpellData* BaseSpellList(RE::Actor* actor)
{
    auto* base = actor ? actor->GetActorBase() : nullptr;
    return base ? base->actorEffects : nullptr;
}

std::string NameOf(const RE::TESForm* form)
{
    if (!form) return {};
    const char* n = form->GetName();
    return n ? std::string(n) : std::string{};
}

namespace {
RE::BGSEquipSlot* DefaultSlot(RE::DEFAULT_OBJECT id)
{
    auto* dom = RE::BGSDefaultObjectManager::GetSingleton();
    return dom ? dom->GetObject<RE::BGSEquipSlot>(id) : nullptr;
}
}  // namespace

RE::BGSEquipSlot* RightHandSlot() { return DefaultSlot(RE::DEFAULT_OBJECT::kRightHandEquip); }
RE::BGSEquipSlot* LeftHandSlot() { return DefaultSlot(RE::DEFAULT_OBJECT::kLeftHandEquip); }
RE::BGSEquipSlot* VoiceSlot() { return DefaultSlot(RE::DEFAULT_OBJECT::kVoiceEquip); }
RE::BGSEquipSlot* HandSlot(Hand hand) { return hand == Hand::Left ? LeftHandSlot() : RightHandSlot(); }

float PlayerAV(RE::ActorValue av)
{
    auto* p = Player();
    if (!p) return 0.0f;
    auto* owner = p->AsActorValueOwner();
    return owner ? owner->GetActorValue(av) : 0.0f;
}

float PlayerMaxAV(RE::ActorValue av)
{
    auto* p = Player();
    if (!p) return 0.0f;
    auto* owner = p->AsActorValueOwner();
    return owner ? owner->GetPermanentActorValue(av) : 0.0f;
}

void RunOnGameThread(std::function<void()> fn)
{
    auto* tasks = SKSE::GetTaskInterface();
    if (!tasks) return;
    tasks->AddTask([fn = std::move(fn)]() {
        try {
            fn();
        } catch (const std::exception& e) {
            logs::error("game-thread task failed: {}", e.what());
        } catch (...) {
            logs::error("game-thread task failed");
        }
    });
}

std::string Fingerprint(RE::TESBoundObject* object, RE::ExtraDataList* extra)
{
    if (!object || !extra) return {};
    std::string fp;
    if (const auto* name = extra->GetByType<RE::ExtraTextDisplayData>(); name && name->displayName.c_str()) {
        fp += std::string("name=") + name->displayName.c_str() + ";";
    }
    if (const auto* ench = extra->GetByType<RE::ExtraEnchantment>(); ench && ench->enchantment) {
        fp += "ench=" + ToRef(ench->enchantment).Key() + ";";
    }
    if (const auto* health = extra->GetByType<RE::ExtraHealth>(); health) {
        fp += std::format("temper={:.2f};", health->health);
    }
    return fp;
}

}  // namespace tvk::plugin
