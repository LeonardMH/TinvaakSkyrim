// SPDX-License-Identifier: MIT
// IGameAdapter over the real game. Every call runs on the game thread, null-checks,
// and logs and returns on failure.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/exec/game_adapter.h"
#include "plugin/input_feed.h"
#include "plugin/player_update_hook.h"

namespace tvk::plugin {

class GameAdapter final : public IGameAdapter {
public:
    // Advances the clock and runs in-engine input sequences. ~30 Hz, game thread.
    void Tick(double realDeltaSec);
    // Sends the input feed's button events. From the PlayerCharacter::Update hook.
    void OnPlayerUpdate(float delta) { feed_.Tick(std::clamp(delta, 0.0f, 0.25f)); }
    void SetShoutHolds(float twoWords, float threeWords)
    {
        hold2_ = twoWords;
        hold3_ = threeWords;
    }
    void SetShoutViaInput(bool on) { shoutViaInput_ = on; }
    // Called with HUD text from Notify().
    std::function<void(const std::string&)> onNotify;

    double Now() const override { return clock_; }
    PlayerStatus GetStatus() override;

    std::optional<SpellInfo> GetSpell(const FormRef& form) override;
    bool PlayerKnows(const FormRef& form) override;
    int ShoutWordsUnlocked(const FormRef& shout) override;
    HandsSnapshot GetHands() override;
    ActionResult RestoreHands(const HandsSnapshot& hands) override;
    ActionResult EquipSpell(const FormRef& spell, Hand hand) override;
    ActionResult EquipVoice(const FormRef& shoutOrPower) override;
    ActionResult FireShout(const FormRef& shout, int words) override;
    ActionResult UsePower(const FormRef& power) override;
    ActionResult CastNative(const FormRef& spell, Hand hand) override;
    ActionResult StartConcentration(const FormRef& spell, Hand hand) override;
    ActionResult StopConcentration() override;
    bool IsConcentrating() override { return concentrating_; }
    ActionResult CastQuick(const FormRef& spell, Hand hand, std::uint32_t targetHandle, float costMult, bool awardXp) override;
    bool IsBusy() override { return sequence_.has_value() || feed_.Active(); }
    void AdjustMagicka(float damage) override;

    bool IsEquipped(const FormRef& item, Hand hand) override;
    int ItemCount(const FormRef& item) override;
    ActionResult EquipItem(const FormRef& item, Hand hand, const std::string& fingerprint) override;
    ActionResult UnequipItem(const FormRef& item) override;
    ActionResult EquipTorch() override;
    ActionResult ClearHands() override;
    ActionResult UseScroll(const FormRef& scroll, Hand hand) override;
    ActionResult Consume(const FormRef& item) override;
    ActionResult ApplyPoison(const FormRef& poison, Hand hand) override;
    std::vector<PotionInfo> GetPotions() override;
    float ActorValueMissing(const std::string& actorValue) override;

    std::vector<EffectInstance> GetEffectsFrom(const FormRef& source) override;
    int DispelInstances(const std::vector<EffectInstance>& instances) override;
    int DispelAllFrom(const FormRef& source) override;
    ActionResult RemoveSpell(const FormRef& spell) override;

    std::vector<OutfitPiece> GetWorn() override;
    bool HasPiece(const OutfitPiece& piece) override;
    ActionResult EquipPiece(const OutfitPiece& piece) override;
    ActionResult UnequipArmorSlots(std::uint32_t slotMask) override;

    std::vector<FollowerInfo> GetFollowers(float range) override;
    bool KnowsAnyWordOfPower() override;
    bool HasReadBook(const FormRef& book) override;
    void Notify(const std::string& text) override;

    // Effects on any actor (tests check follower casts).
    [[nodiscard]] std::vector<EffectInstance> GetEffectsOn(RE::Actor* actor, const FormRef& source);
    // Cancels every running input sequence (load, death).
    void CancelSequences();

private:
    // A multi-step in-engine action: equip, draw, press, wait, restore.
    struct Sequence {
        enum class Kind { Shout, Power, Native, Concentration } kind;
        enum class Stage { Start, WaitDrawn, Press, WaitRelease, Settle, Done } stage = Stage::Start;
        FormRef form;
        Hand hand = Hand::Right;
        int words = 1;
        float hold = 0.0f;
        double stageAt = 0.0;
        bool wasDrawn = true;
        HandsSnapshot before;
    };
    void RunSequence();
    void Advance(Sequence::Stage next);

    double clock_ = 0.0;
    InputFeed feed_;
    std::optional<Sequence> sequence_;
    bool concentrating_ = false;
    Hand concentrationHand_ = Hand::Right;
    double concentrationAt_ = 0.0;
    double concentrationPressAt_ = -1.0;  // when the buttons went down (< 0: not yet)
    bool concentrationSeenBusy_ = false;  // a hand's caster has started the cast
    int concentrationStates_ = -1;        // both casters' states, for logging changes
    float concentrationCost_ = 0.0f;  // per second
    float hold2_ = 0.55f;
    float hold3_ = 1.25f;
    bool shoutViaInput_ = false;
};

}  // namespace tvk::plugin
