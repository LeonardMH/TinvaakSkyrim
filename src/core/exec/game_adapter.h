// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/grammar/command.h"
#include "core/model/form_ref.h"
#include "core/model/outfit.h"

namespace tvk {

enum class SpellCategory : std::uint8_t { Spell, Power, LesserPower, Shout, Ability, Scroll, Other };
enum class CastingType : std::uint8_t { FireAndForget, Concentration, ConstantEffect };
enum class Delivery : std::uint8_t { Self, Touch, Aimed, TargetActor, TargetLocation };

struct SpellInfo {
    FormRef form;
    std::string name;
    SpellCategory category = SpellCategory::Spell;
    CastingType casting = CastingType::FireAndForget;
    Delivery delivery = Delivery::Self;
    bool hostile = false;
    bool twoHanded = false;
    float magickaCost = 0.0f;  // the game's own cost formula for the player, per cast (per second for concentration)
    float chargeTime = 0.0f;   // seconds
    float duration = 0.0f;     // longest effect duration in seconds; 0 for instant
    bool canDualCast = false;  // the player has a perk that dual casts it, and the spell has dual cast effects
    float dualCastCost = 0.0f; // magicka for a dual cast
};

struct PotionEffect {
    std::string key;          // stable effect id, e.g. a form key
    std::string name;         // "Restore Health"
    std::string actorValue;   // "Health" for restore effects, empty otherwise
    float magnitude = 0.0f;
    float duration = 0.0f;
};

struct PotionInfo {
    FormRef form;
    std::string name;
    int count = 0;
    float value = 0.0f;
    std::vector<PotionEffect> effects;
};

struct HandsSnapshot {
    // What occupied each hand and the voice slot (empty FormRef: nothing). Item copies carry a fingerprint.
    FormRef left, right, voice;
    bool leftIsSpell = false, rightIsSpell = false;
    std::string leftFingerprint, rightFingerprint;
    bool weaponDrawn = false;
};

struct PlayerStatus {
    float magicka = 0, magickaMax = 0;
    float health = 0, healthMax = 0;
    float stamina = 0, staminaMax = 0;
    bool dead = false;
    bool staggered = false;     // includes knockdown and ragdoll
    bool inBlockingMenu = false;
    bool weaponDrawn = false;
    float shoutCooldown = 0.0f;  // seconds until the voice is ready
    bool inCombat = false;
    bool sneaking = false;
    bool handsFree = true;       // false while mounted, swimming, sitting, or already attacking or casting
};

struct EffectInstance {
    FormRef source;
    std::uint64_t token = 0;  // identifies the instance within a session; 0 when unknown (after a load)
    float elapsed = 0.0f;
    float duration = 0.0f;    // 0 for permanent

    [[nodiscard]] float Remaining() const noexcept { return duration <= 0.0f ? 1e9f : duration - elapsed; }
};

struct FollowerInfo {
    std::uint32_t handle = 0;
    FormRef base;
    std::string name;
    float distance = 0.0f;
};

struct ActionResult {
    bool ok = true;
    std::string message;  // shown on the HUD on failure, or a short note on success

    static ActionResult Ok(std::string msg = {}) { return { true, std::move(msg) }; }
    static ActionResult Fail(std::string msg) { return { false, std::move(msg) }; }
};

// Everything the executor needs from the game, in core types only. The plugin implements it
// with RE:: calls on the game thread; tests use a fake that simulates the game.
class IGameAdapter {
public:
    virtual ~IGameAdapter() = default;

    // Seconds on a clock that only advances while the game runs.
    [[nodiscard]] virtual double Now() const = 0;
    [[nodiscard]] virtual PlayerStatus GetStatus() = 0;

    // Spells, powers, shouts
    [[nodiscard]] virtual std::optional<SpellInfo> GetSpell(const FormRef& form) = 0;
    [[nodiscard]] virtual bool PlayerKnows(const FormRef& form) = 0;
    [[nodiscard]] virtual int ShoutWordsUnlocked(const FormRef& shout) = 0;
    [[nodiscard]] virtual HandsSnapshot GetHands() = 0;
    virtual ActionResult RestoreHands(const HandsSnapshot& hands) = 0;
    virtual ActionResult EquipSpell(const FormRef& spell, Hand hand) = 0;
    virtual ActionResult EquipVoice(const FormRef& shoutOrPower) = 0;
    // The next four start an in-engine input sequence and return at once; IsBusy() is true until it ends.
    virtual ActionResult FireShout(const FormRef& shout, int words) = 0;
    virtual ActionResult UsePower(const FormRef& power) = 0;
    virtual ActionResult CastNative(const FormRef& spell, Hand hand) = 0;
    virtual ActionResult StartConcentration(const FormRef& spell, Hand hand) = 0;
    virtual ActionResult StopConcentration() = 0;
    [[nodiscard]] virtual bool IsConcentrating() = 0;
    // Script cast from the hand's caster at the target (0: self or crosshair, by delivery).
    // Charges costMult x the game's cost first and refunds if the cast fails; awards XP if asked.
    virtual ActionResult CastQuick(const FormRef& spell, Hand hand, std::uint32_t targetHandle, float costMult,
                                   bool awardXp) = 0;
    [[nodiscard]] virtual bool IsBusy() = 0;
    // Positive damages magicka, negative restores it (balance multiplier on native casts).
    virtual void AdjustMagicka(float damage) = 0;

    // Items
    [[nodiscard]] virtual bool IsEquipped(const FormRef& item, Hand hand) = 0;
    [[nodiscard]] virtual int ItemCount(const FormRef& item) = 0;
    virtual ActionResult EquipItem(const FormRef& item, Hand hand, const std::string& fingerprint) = 0;
    virtual ActionResult UnequipItem(const FormRef& item) = 0;
    virtual ActionResult EquipTorch() = 0;
    virtual ActionResult ClearHands() = 0;
    virtual ActionResult UseScroll(const FormRef& scroll, Hand hand) = 0;
    virtual ActionResult Consume(const FormRef& item) = 0;
    virtual ActionResult ApplyPoison(const FormRef& poison, Hand hand) = 0;
    [[nodiscard]] virtual std::vector<PotionInfo> GetPotions() = 0;
    [[nodiscard]] virtual float ActorValueMissing(const std::string& actorValue) = 0;

    // Active effects
    [[nodiscard]] virtual std::vector<EffectInstance> GetEffectsFrom(const FormRef& source) = 0;
    virtual int DispelInstances(const std::vector<EffectInstance>& instances) = 0;
    virtual int DispelAllFrom(const FormRef& source) = 0;
    virtual ActionResult RemoveSpell(const FormRef& spell) = 0;

    // Outfits
    [[nodiscard]] virtual std::vector<OutfitPiece> GetWorn() = 0;
    [[nodiscard]] virtual bool HasPiece(const OutfitPiece& piece) = 0;
    virtual ActionResult EquipPiece(const OutfitPiece& piece) = 0;
    virtual ActionResult UnequipArmorSlots(std::uint32_t slotMask) = 0;

    // Followers
    [[nodiscard]] virtual std::vector<FollowerInfo> GetFollowers(float range) = 0;

    // Lore unlock
    [[nodiscard]] virtual bool KnowsAnyWordOfPower() = 0;
    [[nodiscard]] virtual bool HasReadBook(const FormRef& book) = 0;

    // HUD line
    virtual void Notify(const std::string& text) = 0;
};

}  // namespace tvk
