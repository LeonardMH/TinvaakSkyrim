// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/re_adapter.h"

#include "plugin/util.h"

namespace tvk::plugin {

namespace {

constexpr std::uint32_t kShieldSlot = 1u << 9;  // biped slot 39

RE::MagicSystem::CastingSource Source(Hand h)
{
    return h == Hand::Left ? RE::MagicSystem::CastingSource::kLeftHand : RE::MagicSystem::CastingSource::kRightHand;
}

SpellCategory Category(RE::MagicSystem::SpellType t)
{
    using T = RE::MagicSystem::SpellType;
    switch (t) {
    case T::kSpell: return SpellCategory::Spell;
    case T::kPower:
    case T::kVoicePower: return SpellCategory::Power;
    case T::kLesserPower: return SpellCategory::LesserPower;
    case T::kAbility: return SpellCategory::Ability;
    case T::kScroll: return SpellCategory::Scroll;
    default: return SpellCategory::Other;
    }
}

CastingType Casting(RE::MagicSystem::CastingType t)
{
    using T = RE::MagicSystem::CastingType;
    switch (t) {
    case T::kConcentration: return CastingType::Concentration;
    case T::kConstantEffect: return CastingType::ConstantEffect;
    default: return CastingType::FireAndForget;
    }
}

Delivery DeliveryOf(RE::MagicSystem::Delivery d)
{
    using D = RE::MagicSystem::Delivery;
    switch (d) {
    case D::kSelf: return Delivery::Self;
    case D::kTouch: return Delivery::Touch;
    case D::kAimed: return Delivery::Aimed;
    case D::kTargetActor: return Delivery::TargetActor;
    case D::kTargetLocation: return Delivery::TargetLocation;
    default: return Delivery::Self;
    }
}

float LongestDuration(const RE::MagicItem* item)
{
    float best = 0.0f;
    if (!item) return best;
    for (const auto* e : item->effects) {
        if (e) best = std::max(best, static_cast<float>(e->effectItem.duration));
    }
    return best;
}

RE::ActorValue SkillOf(RE::MagicItem* item)
{
    if (!item) return RE::ActorValue::kNone;
    auto* costliest = item->GetCostliestEffectItem();
    if (costliest && costliest->baseEffect) return costliest->baseEffect->GetMagickSkill();
    return RE::ActorValue::kNone;
}

std::uint64_t TokenOf(const RE::ActiveEffect* ae)
{
    if (!ae || !ae->spell) return 0;
    return (static_cast<std::uint64_t>(ae->spell->GetFormID()) << 16) | ae->usUniqueID;
}

// Present on the actor. Inactive effects count: a weaker armor spell under a stronger one is
// inactive but still there, and "End <spell>" must remove it too.
bool IsLive(const RE::ActiveEffect* ae)
{
    return ae && !ae->flags.any(RE::ActiveEffect::Flag::kDispelled);
}

// The inventory copy to use: one matching the fingerprint, else worn or favorited, else the most valuable.
struct Copy {
    RE::TESBoundObject* object = nullptr;
    RE::ExtraDataList* extra = nullptr;
    int count = 0;
};

// Equip and unequip at once rather than queued. A queued change keeps the ExtraDataList pointer
// until an AI job processes it, and by then an earlier change can have merged or freed that list
// (it crashed in Actor::AddWornItem). Immediate changes also apply in the order they are made.
void Equip(RE::ActorEquipManager* eq, RE::Actor* actor, RE::TESBoundObject* obj, RE::ExtraDataList* extra, std::uint32_t count,
           const RE::BGSEquipSlot* slot, bool sounds = true)
{
    eq->EquipObject(actor, obj, extra, count, slot, false, false, sounds, false);
}

void Unequip(RE::ActorEquipManager* eq, RE::Actor* actor, RE::TESBoundObject* obj, RE::ExtraDataList* extra, std::uint32_t count,
             const RE::BGSEquipSlot* slot, bool sounds = true)
{
    eq->UnequipObject(actor, obj, extra, count, slot, false, false, sounds, false, nullptr);
}

Copy FindCopy(RE::TESBoundObject* object, const std::string& fingerprint, std::optional<bool> wornLeft = std::nullopt)
{
    Copy best;
    auto* player = Player();
    if (!player || !object) return best;
    auto inv = player->GetInventory([&](RE::TESBoundObject& o) { return &o == object; });
    for (auto& [obj, data] : inv) {
        auto& [count, entry] = data;
        if (count <= 0 || !entry) continue;
        best.object = obj;
        best.count = count;
        if (!entry->extraLists) return best;
        int bestScore = -1;
        for (auto* xl : *entry->extraLists) {
            if (!xl) continue;
            int score = 0;
            if (!fingerprint.empty() && Fingerprint(obj, xl) == fingerprint) score += 1000;
            if (wornLeft.has_value()) {
                if (*wornLeft && xl->HasType(RE::ExtraDataType::kWornLeft)) score += 500;
                if (!*wornLeft && xl->HasType(RE::ExtraDataType::kWorn)) score += 500;
            } else if (xl->HasType(RE::ExtraDataType::kWorn) || xl->HasType(RE::ExtraDataType::kWornLeft)) {
                score += 100;
            }
            if (xl->HasType(RE::ExtraDataType::kHotkey)) score += 50;
            if (xl->HasType(RE::ExtraDataType::kEnchantment)) score += 20;
            if (xl->HasType(RE::ExtraDataType::kHealth)) score += 10;
            if (score > bestScore) {
                bestScore = score;
                best.extra = xl;
            }
        }
    }
    return best;
}

}  // namespace

// ---------------------------------------------------------------- clock and status

void GameAdapter::Tick(double realDeltaSec)
{
    auto* ui = RE::UI::GetSingleton();
    const bool paused = ui && ui->GameIsPaused();
    const float dt = static_cast<float>(std::clamp(realDeltaSec, 0.0, 0.25));
    if (!paused) {
        clock_ += dt;
    }
    if (!paused) {
        if (!PlayerUpdateHookInstalled()) feed_.Tick(dt);  // with the hook, the player update sends them
        RunSequence();
    }
    // Concentration ends when magicka runs out, when the player is knocked about, or when the
    // game itself stopped the cast. A hand's caster is busy while it starts, charges or casts; a
    // dual cast can run on one hand's caster only, so a both-hands hold is busy while either is.
    // The game takes a moment to start the cast after the buttons go down (longer with casting
    // animation mods), so the hold ends on an idle caster only once one was seen busy, or when
    // none has started 3 s after the press.
    if (concentrating_) {
        const auto st = GetStatus();
        std::string why;
        if (!sequence_ && concentrationPressAt_ >= 0.0) {
            if (auto* p = Player()) {
                using S = RE::MagicCaster::State;
                const auto stateOf = [&](Hand h) {
                    auto* caster = p->GetMagicCaster(Source(h));
                    return caster ? static_cast<int>(caster->state.get()) : -1;
                };
                const auto isBusy = [](int state) {
                    return state == static_cast<int>(S::kUnk01) || state == static_cast<int>(S::kUnk02) ||
                           state == static_cast<int>(S::kUnk04) || state == static_cast<int>(S::kCharging) ||
                           state == static_cast<int>(S::kCasting);
                };
                const int right = stateOf(Hand::Right);
                const int left = stateOf(Hand::Left);
                if (right * 16 + left != concentrationStates_) {
                    concentrationStates_ = right * 16 + left;
                    logs::info("concentration: caster states right {}, left {} ({:.2f} s after the press)", right, left,
                               clock_ - concentrationPressAt_);
                }
                bool busy = false;
                if (concentrationHand_ == Hand::Both) {
                    busy = isBusy(right) || isBusy(left);
                } else {
                    busy = isBusy(concentrationHand_ == Hand::Left ? left : right);
                }
                if (busy) {
                    concentrationSeenBusy_ = true;
                } else if (concentrationSeenBusy_) {
                    why = "the game ended the cast";
                } else if (clock_ - concentrationPressAt_ > 3.0) {
                    why = "the cast never started";
                }
            }
        }
        // The game stops a concentration cast a little above zero; holding the button keeps the
        // caster busy, so compare against a fraction of the per-second cost.
        const float floor = std::max(2.0f, concentrationCost_ * 0.25f);
        if (st.magicka <= floor) why = std::format("magicka {:.0f}, at the floor {:.0f}", st.magicka, floor);
        if (st.staggered) why = "staggered or knocked down";
        if (st.dead) why = "dead";
        if (!why.empty()) {
            logs::info("concentration: released after {:.2f} s ({})", clock_ - concentrationAt_, why);
            StopConcentration();
        }
    }
}

PlayerStatus GameAdapter::GetStatus()
{
    PlayerStatus s;
    auto* p = Player();
    if (!p) {
        s.dead = true;
        return s;
    }
    s.magicka = PlayerAV(RE::ActorValue::kMagicka);
    s.magickaMax = PlayerMaxAV(RE::ActorValue::kMagicka);
    s.health = PlayerAV(RE::ActorValue::kHealth);
    s.healthMax = PlayerMaxAV(RE::ActorValue::kHealth);
    s.stamina = PlayerAV(RE::ActorValue::kStamina);
    s.staminaMax = PlayerMaxAV(RE::ActorValue::kStamina);
    s.dead = p->IsDead();
    const auto* state = p->AsActorState();
    s.staggered = p->IsStaggering() || p->IsInRagdollState() ||
                  (state && state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal);
    s.weaponDrawn = state && state->IsWeaponDrawn();
    if (auto* ui = RE::UI::GetSingleton()) {
        s.inBlockingMenu = ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
                           ui->IsMenuOpen(RE::Console::MENU_NAME);
    }
    s.shoutCooldown = p->GetVoiceRecoveryTime();
    s.inCombat = p->IsInCombat();
    s.sneaking = state && state->IsSneaking();
    // Hands a native cast can't borrow: on a horse, in water, seated, or mid attack or cast.
    s.handsFree = !p->IsOnMount() && !(state && (state->IsSwimming() || state->IsSitting())) && !p->IsAttacking() &&
                  p->WhoIsCasting() == 0;
    return s;
}

// ---------------------------------------------------------------- spells

std::optional<SpellInfo> GameAdapter::GetSpell(const FormRef& ref)
{
    auto* form = Lookup(ref);
    if (!form) return std::nullopt;
    SpellInfo info;
    info.form = ref;
    info.name = NameOf(form);
    if (auto* shout = form->As<RE::TESShout>()) {
        info.category = SpellCategory::Shout;
        return info;
    }
    auto* item = form->As<RE::MagicItem>();
    if (!item) return std::nullopt;
    info.category = Category(item->GetSpellType());
    info.casting = Casting(item->GetCastingType());
    info.delivery = DeliveryOf(item->GetDelivery());
    info.hostile = item->IsHostile();
    if (auto* spell = form->As<RE::SpellItem>()) {
        info.twoHanded = spell->IsTwoHanded();
        info.chargeTime = spell->GetChargeTime();
    }
    info.magickaCost = Player() ? item->CalculateMagickaCost(Player()) : 0.0f;
    info.duration = LongestDuration(item);
    // A dual cast needs a perk with the Can Dual Cast Spell entry point (the vanilla school perks,
    // or an overhaul's own) and a spell that has dual cast effects.
    if (auto* p = Player(); p && item->GetSpellType() == RE::MagicSystem::SpellType::kSpell && !item->GetNoDualCastModifications()) {
        float can = 0.0f;
        RE::BGSEntryPoint::HandleEntryPoint(RE::BGSEntryPoint::ENTRY_POINT::kCanDualCastSpell, p, item, &can);
        info.canDualCast = can != 0.0f;
    }
    float dualMult = 2.8f;
    if (auto* gs = RE::GameSettingCollection::GetSingleton()) {
        if (auto* setting = gs->GetSetting("fMagicDualCastingCostMult")) dualMult = setting->GetFloat();
    }
    info.dualCastCost = info.magickaCost * dualMult;
    return info;
}

bool GameAdapter::PlayerKnows(const FormRef& ref)
{
    auto* p = Player();
    auto* form = Lookup(ref);
    if (!p || !form) return false;
    if (auto* spell = form->As<RE::SpellItem>()) {
        return p->HasSpell(spell);
    }
    if (auto* shout = form->As<RE::TESShout>()) {
        auto* list = BaseSpellList(p);
        if (!list || !list->shouts) return false;
        for (std::uint32_t i = 0; i < list->numShouts; ++i) {
            if (list->shouts[i] == shout) return true;
        }
    }
    return false;
}

int GameAdapter::ShoutWordsUnlocked(const FormRef& ref)
{
    auto* shout = LookupAs<RE::TESShout>(ref);
    if (!shout || !PlayerKnows(ref)) return 0;
    int n = 0;
    for (const auto& v : shout->variations) {
        if (!v.word || !(v.word->GetFormFlags() & RE::TESForm::RecordFlags::kUnlocked)) break;
        ++n;
    }
    return n;
}

HandsSnapshot GameAdapter::GetHands()
{
    HandsSnapshot h;
    auto* p = Player();
    if (!p) return h;
    auto* left = p->GetEquippedObject(true);
    auto* right = p->GetEquippedObject(false);
    h.left = ToRef(left);
    h.right = ToRef(right);
    h.leftIsSpell = left && left->Is(RE::FormType::Spell);
    h.rightIsSpell = right && right->Is(RE::FormType::Spell);
    h.voice = ToRef(p->GetActorRuntimeData().selectedPower);
    if (const auto* state = p->AsActorState()) h.weaponDrawn = state->IsWeaponDrawn();
    return h;
}

ActionResult GameAdapter::RestoreHands(const HandsSnapshot& h)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    if (!p || !eq) return ActionResult::Fail("no player");
    auto restore = [&](const FormRef& ref, bool isSpell, Hand hand) {
        auto* now = p->GetEquippedObject(hand == Hand::Left);
        if (ToRef(now) == ref) return;
        if (!ref.Valid()) {
            if (now && now->Is(RE::FormType::Spell)) p->DeselectSpell(now->As<RE::SpellItem>());
            else if (auto* obj = now ? now->As<RE::TESBoundObject>() : nullptr) Unequip(eq, p, obj, nullptr, 1, HandSlot(hand));
            return;
        }
        if (isSpell) {
            if (auto* s = LookupAs<RE::SpellItem>(ref)) eq->EquipSpell(p, s, HandSlot(hand));
        } else if (auto* obj = LookupAs<RE::TESBoundObject>(ref)) {
            const auto& fp = hand == Hand::Left ? h.leftFingerprint : h.rightFingerprint;
            const auto copy = FindCopy(obj, fp, hand == Hand::Left);
            if (copy.count > 0) Equip(eq, p, obj, fp.empty() ? nullptr : copy.extra, 1, HandSlot(hand));
        }
    };
    restore(h.right, h.rightIsSpell, Hand::Right);
    restore(h.left, h.leftIsSpell, Hand::Left);
    if (h.voice.Valid() && !(ToRef(p->GetActorRuntimeData().selectedPower) == h.voice)) {
        EquipVoice(h.voice);
    }
    return ActionResult::Ok();
}

ActionResult GameAdapter::EquipSpell(const FormRef& ref, Hand hand)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    auto* spell = LookupAs<RE::SpellItem>(ref);
    if (!p || !eq || !spell) return ActionResult::Fail("Spell not found");
    if (hand == Hand::Both) {
        eq->EquipSpell(p, spell, RightHandSlot());
        eq->EquipSpell(p, spell, LeftHandSlot());
    } else {
        eq->EquipSpell(p, spell, HandSlot(hand));
    }
    return ActionResult::Ok();
}

ActionResult GameAdapter::EquipVoice(const FormRef& ref)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    auto* form = Lookup(ref);
    if (!p || !eq || !form) return ActionResult::Fail("Not found");
    if (auto* shout = form->As<RE::TESShout>()) {
        eq->EquipShout(p, shout);
        return ActionResult::Ok();
    }
    if (auto* spell = form->As<RE::SpellItem>()) {
        eq->EquipSpell(p, spell, VoiceSlot());
        return ActionResult::Ok();
    }
    return ActionResult::Fail("Not a shout or power");
}

void GameAdapter::Advance(Sequence::Stage next)
{
    sequence_->stage = next;
    sequence_->stageAt = clock_;
}

ActionResult GameAdapter::FireShout(const FormRef& ref, int words)
{
    if (sequence_) return ActionResult::Fail("Busy");
    auto* shout = LookupAs<RE::TESShout>(ref);
    if (!shout) return ActionResult::Fail("Shout not found");
    if (!shoutViaInput_ || !PlayerUpdateHookInstalled()) {
        // Fallback (spike S3): fed from SKSE tasks the shout handler never shouts, so without the
        // player update hook cast the word-count spell from the voice and start the recovery the
        // way the game does. No animation, and shouts that move the player (Whirlwind Sprint) don't.
        auto* p = Player();
        const int n = std::clamp(words, 1, 3) - 1;
        auto* spell = shout->variations[n].spell;
        auto* caster = p ? p->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant) : nullptr;
        auto* owner = p ? p->AsActorValueOwner() : nullptr;
        if (!spell || !caster || !owner) return ActionResult::Fail("Shout not available");
        caster->CastSpellImmediate(spell, false, nullptr, 1.0f, false, 0.0f, p);
        auto* proc = p->GetActorRuntimeData().currentProcess;
        if (proc && proc->high) {
            proc->high->voiceRecoveryTime = shout->variations[n].recoveryTime * owner->GetActorValue(RE::ActorValue::kShoutRecoveryMult);
        }
        return ActionResult::Ok();
    }
    Sequence s{ Sequence::Kind::Shout };
    s.form = ref;
    s.words = std::clamp(words, 1, 3);
    // Tap for one word; hold longer for more. The game counts the words while the button is held.
    s.hold = s.words == 1 ? 0.05f : (s.words == 2 ? hold2_ : hold3_);
    s.before = GetHands();
    sequence_ = s;
    Advance(Sequence::Stage::Start);
    RunSequence();
    return ActionResult::Ok();
}

ActionResult GameAdapter::UsePower(const FormRef& ref)
{
    if (sequence_) return ActionResult::Fail("Busy");
    if (!LookupAs<RE::SpellItem>(ref)) return ActionResult::Fail("Power not found");
    Sequence s{ Sequence::Kind::Power };
    s.form = ref;
    s.hold = 0.05f;
    s.before = GetHands();
    sequence_ = s;
    Advance(Sequence::Stage::Start);
    RunSequence();
    return ActionResult::Ok();
}

ActionResult GameAdapter::CastNative(const FormRef& ref, Hand hand)
{
    if (sequence_) return ActionResult::Fail("Busy");
    auto* spell = LookupAs<RE::SpellItem>(ref);
    if (!spell) return ActionResult::Fail("Spell not found");
    Sequence s{ Sequence::Kind::Native };
    s.form = ref;
    s.hand = hand;  // both hands: a dual cast with the perk, else one cast from each
    s.hold = std::max(spell->GetChargeTime(), 0.0f) + 0.15f;
    s.before = GetHands();
    sequence_ = s;
    Advance(Sequence::Stage::Start);
    RunSequence();
    return ActionResult::Ok();
}

ActionResult GameAdapter::StartConcentration(const FormRef& ref, Hand hand)
{
    if (sequence_) return ActionResult::Fail("Busy");
    auto* spell = LookupAs<RE::SpellItem>(ref);
    if (!spell) return ActionResult::Fail("Spell not found");
    if (concentrating_) StopConcentration();
    Sequence s{ Sequence::Kind::Concentration };
    s.form = ref;
    s.hand = hand;
    s.hold = -1.0f;
    s.before = GetHands();
    sequence_ = s;
    Advance(Sequence::Stage::Start);
    RunSequence();
    concentrating_ = true;
    concentrationHand_ = hand;
    concentrationAt_ = clock_;
    concentrationPressAt_ = -1.0;
    concentrationSeenBusy_ = false;
    concentrationStates_ = -1;
    concentrationCost_ = Player() ? spell->CalculateMagickaCost(Player()) : 0.0f;
    return ActionResult::Ok();
}

ActionResult GameAdapter::StopConcentration()
{
    if (!concentrating_) return ActionResult::Fail("Nothing to release");
    feed_.Release(Control::RightAttack);
    feed_.Release(Control::LeftAttack);
    concentrating_ = false;
    if (sequence_ && sequence_->kind == Sequence::Kind::Concentration) {
        sequence_.reset();
    }
    return ActionResult::Ok();
}

void GameAdapter::RunSequence()
{
    if (!sequence_) return;
    auto& s = *sequence_;
    auto* p = Player();
    if (!p || p->IsDead()) {
        CancelSequences();
        return;
    }
    const double inStage = clock_ - s.stageAt;
    const auto* state = p->AsActorState();
    const bool drawn = state && state->IsWeaponDrawn();
    auto pressHand = [&](float hold) {
        if (s.hand == Hand::Both) {
            feed_.Press(Control::RightAttack, hold);
            feed_.Press(Control::LeftAttack, hold);
        } else {
            feed_.Press(s.hand == Hand::Left ? Control::LeftAttack : Control::RightAttack, hold);
        }
    };

    switch (s.stage) {
    case Sequence::Stage::Start:
        if (s.kind == Sequence::Kind::Shout || s.kind == Sequence::Kind::Power) {
            EquipVoice(s.form);
            Advance(Sequence::Stage::Press);
        } else {
            EquipSpell(s.form, s.hand);
            s.wasDrawn = drawn;
            if (!drawn) p->DrawWeaponMagicHands(true);
            Advance(Sequence::Stage::WaitDrawn);
        }
        break;
    case Sequence::Stage::WaitDrawn:
        // Hands come up with the draw animation. The state says drawn before the hands can cast:
        // a press in that gap is ignored (fed from the player update it lands there), so a draw
        // from sheathed gets half a second; readied hands only need the equip to land.
        if ((drawn && inStage > (s.wasDrawn ? 0.15 : 0.5)) || inStage > 2.5) Advance(Sequence::Stage::Press);
        break;
    case Sequence::Stage::Press:
        if (inStage < 0.05) break;  // let the equip land first
        if (s.kind == Sequence::Kind::Shout || s.kind == Sequence::Kind::Power) {
            feed_.Press(Control::Shout, s.hold);
        } else {
            pressHand(s.hold);
        }
        if (s.kind == Sequence::Kind::Concentration) {
            concentrationPressAt_ = clock_;
            sequence_.reset();  // held until StopConcentration
            return;
        }
        Advance(Sequence::Stage::WaitRelease);
        break;
    case Sequence::Stage::WaitRelease:
        if (!feed_.Active()) {
            if (s.kind == Sequence::Kind::Shout || s.kind == Sequence::Kind::Power) {
                bool shouting = false;
                p->GetGraphVariableBool("IsShouting", shouting);
                logs::info("shout sequence: released after {:.2f} s; IsShouting {}, voice cooldown {:.2f}, voice slot {}", s.hold, shouting,
                           p->GetVoiceRecoveryTime(), NameOf(p->GetActorRuntimeData().selectedPower));
            }
            Advance(Sequence::Stage::Settle);
        }
        break;
    case Sequence::Stage::Settle: {
        // Let the release animation and the spell leave the hand before putting things back.
        const double settle = (s.kind == Sequence::Kind::Native) ? 0.6 : 1.2;
        if (inStage < settle) break;
        if (s.kind == Sequence::Kind::Native) {
            RestoreHands(s.before);
            if (!s.wasDrawn) p->DrawWeaponMagicHands(false);
        } else if (s.before.voice.Valid() && !(s.before.voice == s.form)) {
            EquipVoice(s.before.voice);
        }
        Advance(Sequence::Stage::Done);
        break;
    }
    case Sequence::Stage::Done:
        sequence_.reset();
        break;
    }
}

void GameAdapter::CancelSequences()
{
    feed_.ReleaseAll();
    feed_.Tick(0.0f);
    sequence_.reset();
    concentrating_ = false;
}

ActionResult GameAdapter::CastQuick(const FormRef& ref, Hand hand, std::uint32_t targetHandle, float costMult, bool awardXp)
{
    auto* p = Player();
    auto* item = LookupAs<RE::MagicItem>(ref);
    if (!p || !item) return ActionResult::Fail("Spell not found");
    auto* caster = p->GetMagicCaster(Source(hand == Hand::Left ? Hand::Left : Hand::Right));
    if (!caster) return ActionResult::Fail("No caster");
    const float cost = item->CalculateMagickaCost(p) * costMult;
    auto* owner = p->AsActorValueOwner();
    if (!owner) return ActionResult::Fail("No player");
    if (owner->GetActorValue(RE::ActorValue::kMagicka) + 0.01f < cost) return ActionResult::Fail("Not enough magicka");

    RE::TESObjectREFR* target = nullptr;
    RE::NiPointer<RE::Actor> targetActor;
    if (targetHandle != 0) {
        if (!RE::LookupReferenceByHandle(static_cast<RE::RefHandle>(targetHandle), targetActor) || !targetActor) {
            return ActionResult::Fail("Target not found");
        }
        target = targetActor.get();
    } else if (item->GetDelivery() == RE::MagicSystem::Delivery::kSelf) {
        target = p;
    } else {
        target = p->GetActorRuntimeData().currentCombatTarget.get().get();
    }
    if (cost > 0.0f) owner->DamageActorValue(RE::ActorValue::kMagicka, cost);
    caster->CastSpellImmediate(item, false, target, 1.0f, false, 0.0f, p);
    if (awardXp) {
        const auto skill = SkillOf(item);
        // Skill use for a spell is its base cost, the same points a hand cast awards.
        const float base = item->CalculateMagickaCost(nullptr);
        if (skill != RE::ActorValue::kNone && base > 0.0f) p->AddSkillExperience(skill, base);
    }
    return ActionResult::Ok();
}

void GameAdapter::AdjustMagicka(float damage)
{
    auto* p = Player();
    auto* owner = p ? p->AsActorValueOwner() : nullptr;
    if (!owner) return;
    if (damage > 0.0f) owner->DamageActorValue(RE::ActorValue::kMagicka, damage);
    else if (damage < 0.0f) owner->RestoreActorValue(RE::ActorValue::kMagicka, -damage);
}

// ---------------------------------------------------------------- items

bool GameAdapter::IsEquipped(const FormRef& item, Hand hand)
{
    auto* p = Player();
    return p && ToRef(p->GetEquippedObject(hand == Hand::Left)) == item;
}

int GameAdapter::ItemCount(const FormRef& item)
{
    auto* p = Player();
    auto* obj = LookupAs<RE::TESBoundObject>(item);
    if (!p || !obj) return 0;
    auto counts = p->GetInventoryCounts([&](RE::TESBoundObject& o) { return &o == obj; });
    auto it = counts.find(obj);
    return it == counts.end() ? 0 : it->second;
}

ActionResult GameAdapter::EquipItem(const FormRef& item, Hand hand, const std::string& fingerprint)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    auto* obj = LookupAs<RE::TESBoundObject>(item);
    if (!p || !eq || !obj) return ActionResult::Fail("Item not found");
    // A second copy for the left hand must not be the one already in the right.
    std::optional<bool> wornLeft;
    if (hand == Hand::Left) wornLeft = true;
    auto copy = FindCopy(obj, fingerprint, wornLeft);
    if (copy.count <= 0) return ActionResult::Fail(NameOf(obj) + " not carried");
    const RE::BGSEquipSlot* slot = nullptr;
    if (obj->Is(RE::FormType::Weapon) || obj->Is(RE::FormType::Scroll) || obj->Is(RE::FormType::Light)) {
        slot = HandSlot(hand);
    }
    if (hand == Hand::Left && IsEquipped(item, Hand::Right) && copy.count < 2) {
        return ActionResult::Fail("Only one " + NameOf(obj));
    }
    // Name a copy only when one was asked for (outfits and recitals record fingerprints);
    // otherwise the game picks, as it does from its own inventory menu. A copy's extra data list
    // handed to the game crashed in Actor::AddWornItem twice (spike S7).
    RE::ExtraDataList* extra = fingerprint.empty() ? nullptr : copy.extra;
    if (hand == Hand::Left && extra && extra->HasType(RE::ExtraDataType::kWorn)) extra = nullptr;  // that one is in the right hand
    // Ammo equips as a stack.
    const int count = obj->Is(RE::FormType::Ammo) ? std::max(copy.count, 1) : 1;
    logs::info("equip {} ({} hand, {} of {}{})", NameOf(obj), hand == Hand::Left ? "left" : "right", count, copy.count,
               extra ? ", copy '" + fingerprint + "'" : std::string());
    Equip(eq, p, obj, extra, count, slot);
    return ActionResult::Ok();
}

ActionResult GameAdapter::UnequipItem(const FormRef& item)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    auto* obj = LookupAs<RE::TESBoundObject>(item);
    if (!p || !eq || !obj) return ActionResult::Fail("Item not found");
    Unequip(eq, p, obj, nullptr, 1, nullptr);  // the game finds the worn copy
    return ActionResult::Ok();
}

ActionResult GameAdapter::EquipTorch()
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    if (!p || !eq) return ActionResult::Fail("no player");
    auto inv = p->GetInventory([](RE::TESBoundObject& o) {
        auto* light = o.As<RE::TESObjectLIGH>();
        return light && light->CanBeCarried();
    });
    for (auto& [obj, data] : inv) {
        if (data.first > 0) {
            Equip(eq, p, obj, nullptr, 1, LeftHandSlot());
            return ActionResult::Ok();
        }
    }
    return ActionResult::Fail("No torch");
}

ActionResult GameAdapter::ClearHands()
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    if (!p || !eq) return ActionResult::Fail("no player");
    for (bool left : { false, true }) {
        auto* form = p->GetEquippedObject(left);
        if (!form) continue;
        if (auto* spell = form->As<RE::SpellItem>()) {
            p->DeselectSpell(spell);
        } else if (auto* obj = form->As<RE::TESBoundObject>()) {
            Unequip(eq, p, obj, nullptr, 1, left ? LeftHandSlot() : RightHandSlot());
        }
    }
    return ActionResult::Ok();
}

ActionResult GameAdapter::UseScroll(const FormRef& ref, Hand hand)
{
    auto* p = Player();
    auto* scroll = LookupAs<RE::ScrollItem>(ref);
    if (!p || !scroll) return ActionResult::Fail("Scroll not found");
    if (ItemCount(ref) <= 0) return ActionResult::Fail("No " + NameOf(scroll));
    auto r = CastQuick(ref, hand, 0, 0.0f, false);  // scrolls cost no magicka
    if (!r.ok) return r;
    p->RemoveItem(scroll, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
    return ActionResult::Ok();
}

ActionResult GameAdapter::Consume(const FormRef& ref)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    auto* item = LookupAs<RE::AlchemyItem>(ref);
    if (!p || !eq || !item) return ActionResult::Fail("Not found");
    if (ItemCount(ref) <= 0) return ActionResult::Fail("No " + NameOf(item));
    // Equipping an alchemy item consumes it, the way the game does from the inventory.
    Equip(eq, p, item, nullptr, 1, nullptr);
    return ActionResult::Ok();
}

ActionResult GameAdapter::ApplyPoison(const FormRef& ref, Hand hand)
{
    auto* p = Player();
    auto* poison = LookupAs<RE::AlchemyItem>(ref);
    if (!p || !poison || !poison->IsPoison()) return ActionResult::Fail("Poison not found");
    if (ItemCount(ref) <= 0) return ActionResult::Fail("No " + NameOf(poison));
    auto* weaponForm = p->GetEquippedObject(hand == Hand::Left);
    auto* weapon = weaponForm ? weaponForm->As<RE::TESObjectWEAP>() : nullptr;
    if (!weapon) return ActionResult::Fail(std::string("No weapon in the ") + (hand == Hand::Left ? "left" : "right") + " hand");
    auto copy = FindCopy(weapon, {}, hand == Hand::Left);
    if (!copy.extra) return ActionResult::Fail("Weapon not found");
    // Spike S7: the poisoned weapon carries ExtraPoison. One dose; perks that add doses are
    // applied by the game when it poisons from the inventory, which needs its menu.
    if (auto* existing = copy.extra->GetByType<RE::ExtraPoison>()) {
        existing->poison = poison;
        existing->count = 1;
    } else {
        copy.extra->Add(new RE::ExtraPoison(poison, 1));
    }
    p->RemoveItem(poison, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
    return ActionResult::Ok();
}

std::vector<PotionInfo> GameAdapter::GetPotions()
{
    std::vector<PotionInfo> out;
    auto* p = Player();
    if (!p) return out;
    auto inv = p->GetInventory([](RE::TESBoundObject& o) {
        auto* a = o.As<RE::AlchemyItem>();
        return a && !a->IsPoison() && !a->IsFood();
    });
    for (auto& [obj, data] : inv) {
        auto* a = obj->As<RE::AlchemyItem>();
        if (!a || data.first <= 0) continue;
        PotionInfo info;
        info.form = ToRef(a);
        info.name = NameOf(a);
        info.count = data.first;
        info.value = static_cast<float>(a->GetGoldValue());
        for (const auto* e : a->effects) {
            if (!e || !e->baseEffect) continue;
            PotionEffect pe;
            pe.key = ToRef(e->baseEffect).Key();
            pe.name = NameOf(e->baseEffect);
            pe.magnitude = e->effectItem.magnitude;
            pe.duration = static_cast<float>(e->effectItem.duration);
            const auto av = e->baseEffect->data.primaryAV;
            const bool restore = e->baseEffect->HasArchetype(RE::EffectSetting::Archetype::kValueModifier) &&
                                 !e->baseEffect->IsDetrimental() && e->effectItem.duration <= 1;
            if (restore && (av == RE::ActorValue::kHealth || av == RE::ActorValue::kMagicka || av == RE::ActorValue::kStamina)) {
                pe.actorValue = av == RE::ActorValue::kHealth ? "Health" : (av == RE::ActorValue::kMagicka ? "Magicka" : "Stamina");
            }
            info.effects.push_back(std::move(pe));
        }
        out.push_back(std::move(info));
    }
    return out;
}

float GameAdapter::ActorValueMissing(const std::string& av)
{
    const auto id = av == "Health" ? RE::ActorValue::kHealth : (av == "Magicka" ? RE::ActorValue::kMagicka : RE::ActorValue::kStamina);
    return std::max(0.0f, PlayerMaxAV(id) - PlayerAV(id));
}

// ---------------------------------------------------------------- effects

std::vector<EffectInstance> GameAdapter::GetEffectsOn(RE::Actor* actor, const FormRef& source)
{
    std::vector<EffectInstance> out;
    if (!actor) return out;
    auto* src = Lookup(source);
    auto* target = actor->AsMagicTarget();
    if (!src || !target) return out;
    target->VisitActiveEffects([&](RE::ActiveEffect* ae) {
        if (IsLive(ae) && ae->spell == src) {
            out.push_back({ source, TokenOf(ae), ae->elapsedSeconds, ae->duration });
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    return out;
}

std::vector<EffectInstance> GameAdapter::GetEffectsFrom(const FormRef& source) { return GetEffectsOn(Player(), source); }

int GameAdapter::DispelInstances(const std::vector<EffectInstance>& instances)
{
    auto* p = Player();
    auto* target = p ? p->AsMagicTarget() : nullptr;
    if (!target) return 0;
    int n = 0;
    target->VisitActiveEffects([&](RE::ActiveEffect* ae) {
        if (!IsLive(ae)) return RE::BSContainer::ForEachResult::kContinue;
        const auto token = TokenOf(ae);
        for (const auto& i : instances) {
            const bool byToken = i.token != 0 && i.token == token;
            // After a load tokens are unknown; the elapsed time saved with the ledger identifies the instance.
            const bool byElapsed = i.token == 0 && ae->spell && ToRef(ae->spell) == i.source &&
                                   std::abs(ae->elapsedSeconds - i.elapsed) < 1.5f;
            if (byToken || byElapsed) {
                ae->Dispel(true);
                ++n;
                break;
            }
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    return n;
}

int GameAdapter::DispelAllFrom(const FormRef& source)
{
    auto* p = Player();
    auto* target = p ? p->AsMagicTarget() : nullptr;
    auto* src = Lookup(source);
    if (!target || !src) return 0;
    int n = 0;
    target->VisitActiveEffects([&](RE::ActiveEffect* ae) {
        if (IsLive(ae) && ae->spell == src) {
            ae->Dispel(true);
            ++n;
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    return n;
}

ActionResult GameAdapter::RemoveSpell(const FormRef& ref)
{
    auto* p = Player();
    auto* spell = LookupAs<RE::SpellItem>(ref);
    if (!p || !spell) return ActionResult::Fail("Spell not found");
    p->RemoveSpell(spell);
    return ActionResult::Ok();
}

// ---------------------------------------------------------------- outfits

std::vector<OutfitPiece> GameAdapter::GetWorn()
{
    std::vector<OutfitPiece> out;
    auto* p = Player();
    if (!p) return out;
    auto inv = p->GetInventory();
    for (auto& [obj, data] : inv) {
        auto& entry = data.second;
        if (!entry || !entry->extraLists || data.first <= 0) continue;
        for (auto* xl : *entry->extraLists) {
            if (!xl) continue;
            const bool worn = xl->HasType(RE::ExtraDataType::kWorn);
            const bool wornLeft = xl->HasType(RE::ExtraDataType::kWornLeft);
            if (!worn && !wornLeft) continue;
            OutfitPiece piece;
            piece.form = ToRef(obj);
            if (!piece.form.Valid()) continue;
            piece.fingerprint = Fingerprint(obj, xl);
            piece.name = NameOf(obj);
            if (auto* armor = obj->As<RE::TESObjectARMO>()) {
                piece.slotMask = armor->GetSlotMask().underlying();
                piece.kind = (piece.slotMask & kShieldSlot) ? PieceKind::LeftHand : PieceKind::Armor;
            } else if (obj->Is(RE::FormType::Ammo)) {
                continue;  // reported below from the game's current ammo
            } else if (obj->Is(RE::FormType::Weapon, RE::FormType::Light)) {
                piece.kind = wornLeft ? PieceKind::LeftHand : PieceKind::RightHand;
            } else {
                continue;
            }
            out.push_back(std::move(piece));
        }
    }
    if (auto* ammo = p->GetCurrentAmmo()) {
        out.push_back({ PieceKind::Ammo, ToRef(ammo), 0, {}, NameOf(ammo) });
    }
    for (bool left : { false, true }) {
        auto* form = p->GetEquippedObject(left);
        if (form && form->Is(RE::FormType::Spell)) {
            out.push_back({ left ? PieceKind::SpellLeft : PieceKind::SpellRight, ToRef(form), 0, {}, NameOf(form) });
        }
    }
    return out;
}

bool GameAdapter::HasPiece(const OutfitPiece& piece)
{
    if (piece.kind == PieceKind::SpellLeft || piece.kind == PieceKind::SpellRight) return PlayerKnows(piece.form);
    return ItemCount(piece.form) > 0;
}

ActionResult GameAdapter::EquipPiece(const OutfitPiece& piece)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    if (!p || !eq) return ActionResult::Fail("no player");
    switch (piece.kind) {
    case PieceKind::SpellRight: return EquipSpell(piece.form, Hand::Right);
    case PieceKind::SpellLeft: return EquipSpell(piece.form, Hand::Left);
    default: break;
    }
    auto* obj = LookupAs<RE::TESBoundObject>(piece.form);
    if (!obj) return ActionResult::Fail("missing");
    auto copy = FindCopy(obj, piece.fingerprint);
    if (copy.count <= 0) return ActionResult::Fail("not carried");
    const RE::BGSEquipSlot* slot = nullptr;
    if (piece.kind == PieceKind::RightHand && !obj->Is(RE::FormType::Armor)) slot = RightHandSlot();
    if (piece.kind == PieceKind::LeftHand && !obj->Is(RE::FormType::Armor)) slot = LeftHandSlot();
    Equip(eq, p, obj, piece.fingerprint.empty() ? nullptr : copy.extra, 1, slot);
    return ActionResult::Ok();
}

ActionResult GameAdapter::UnequipArmorSlots(std::uint32_t mask)
{
    auto* p = Player();
    auto* eq = RE::ActorEquipManager::GetSingleton();
    if (!p || !eq) return ActionResult::Fail("no player");
    for (const auto& w : GetWorn()) {
        if (w.kind != PieceKind::Armor || !(w.slotMask & mask)) continue;
        auto* obj = LookupAs<RE::TESBoundObject>(w.form);
        if (!obj) continue;
        Unequip(eq, p, obj, nullptr, 1, nullptr, false);  // one copy of a piece can be worn
    }
    return ActionResult::Ok();
}

// ---------------------------------------------------------------- followers and lore

std::vector<FollowerInfo> GameAdapter::GetFollowers(float range)
{
    std::vector<FollowerInfo> out;
    auto* p = Player();
    auto* lists = RE::ProcessLists::GetSingleton();
    if (!p || !lists) return out;
    lists->ForEachHighActor([&](RE::Actor* a) {
        if (a && a != p && !a->IsDead() && a->IsPlayerTeammate()) {
            const float d = a->GetDistance(p);
            if (d <= range) {
                out.push_back({ a->GetHandle().native_handle(), ToRef(a->GetActorBase()), a->GetDisplayFullName() ? a->GetDisplayFullName() : "", d });
            }
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    return out;
}

bool GameAdapter::KnowsAnyWordOfPower()
{
    auto* dh = RE::TESDataHandler::GetSingleton();
    if (!dh) return false;
    for (auto* w : dh->GetFormArray<RE::TESWordOfPower>()) {
        if (w && (w->GetFormFlags() & RE::TESForm::RecordFlags::kKnown)) return true;
    }
    return false;
}

bool GameAdapter::HasReadBook(const FormRef& ref)
{
    auto* book = LookupAs<RE::TESObjectBOOK>(ref);
    return book && book->IsRead();
}

void GameAdapter::Notify(const std::string& text)
{
    if (onNotify) onNotify(text);
}

}  // namespace tvk::plugin
