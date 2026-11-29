// SPDX-License-Identifier: MIT
#pragma once

#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "core/exec/game_adapter.h"
#include "core/maintain/maintainer.h"
#include "core/match/matcher.h"
#include "core/model/outfit.h"
#include "core/model/recital.h"
#include "core/model/settings.h"
#include "core/recital/ledger.h"
#include "core/recital/recorder.h"
#include "core/recital/runner.h"

namespace tvk {

// This character's recitals, outfits and undo state; saved in the SKSE co-save.
struct CharacterData {
    std::vector<Recital> recitals;
    std::vector<Outfit> outfits;
    UndoLedger ledger;
    std::deque<std::vector<OutfitPiece>> previousOutfits;  // newest first, at most 10
    std::vector<MaintainedSpell> maintained;                // kept up by recasting

    void Clear()
    {
        recitals.clear();
        outfits.clear();
        maintained.clear();
        ledger.Clear();
        previousOutfits.clear();
    }
};

struct ExecResult {
    bool ok = true;
    std::string hud;       // the HUD line
    bool vocabularyChanged = false;
};

// Turns matched commands into game actions. Runs on the game thread.
class Executor : public IStepRunner {
public:
    Executor(IGameAdapter& game, const Settings& settings, CharacterData& data);

    ExecResult Execute(const Command& command);

    // Drives the recital runner, recording timeout and other timed work. ~30 Hz.
    void Tick();

    // The player cast or consumed something by hand (game events), for recital recording.
    void OnPlayerCast(const FormRef& spell, const std::string& name);
    void OnPlayerConsumed(const FormRef& item, const std::string& name);

    [[nodiscard]] bool ListeningPaused() const noexcept { return paused_; }
    void SetListeningPaused(bool paused) noexcept { paused_ = paused; }

    [[nodiscard]] RecitalRecorder& Recorder() noexcept { return recorder_; }
    [[nodiscard]] RecitalRunner& Runner() noexcept { return runner_; }
    [[nodiscard]] CharacterData& Data() noexcept { return data_; }
    [[nodiscard]] Maintainer& Maintain() noexcept { return maintainer_; }
    // Stops keeping this spell up; true if it was maintained.
    bool StopMaintaining(const FormRef& spell);

    // Undo one recital ("End <recital>"). Public for the menu's button.
    ExecResult EndRecital(const Recital& recital);
    ExecResult WearOutfit(const Outfit& outfit);
    ExecResult RunRecital(const Recital& recital);

    // HUD notes from timed work (recital finished, recording timed out).
    std::function<void(const std::string&)> onNote;

    // IStepRunner
    ActionResult RunCast(const FormRef& spell, CastMode mode, float costMult) override;
    ActionResult RunConsume(const FormRef& item) override;
    ActionResult RunOutfit(const std::string& outfitId) override;
    bool OutfitExists(const std::string& outfitId) override;

private:
    ExecResult Fail(std::string why) { return { false, std::move(why), false }; }
    ExecResult Ok(std::string what) { return { true, std::move(what), false }; }

    [[nodiscard]] std::optional<std::string> LockedReason();
    [[nodiscard]] std::optional<std::string> CooldownReason();
    void MarkVoiceCast();
    Hand ChooseSpellHand(const FormRef& spell, bool twoHanded, std::optional<Hand> asked);
    Hand ChooseItemHand(const VocabEntry& item, std::optional<Hand> asked);
    void RecordStep(RecitalStep step);

    ExecResult EquipSpell(const Command& c);
    ExecResult CastSpell(const Command& c);
    ExecResult CastOnFollower(const Command& c);
    ExecResult HoldSpell(const Command& c);
    ExecResult MaintainSpell(const Command& c);
    ExecResult Shout(const Command& c);
    ExecResult EquipItem(const Command& c);
    ExecResult DrinkEffect(const Command& c);
    ExecResult SaveOutfit(const Command& c);
    ExecResult SealRecital(const Command& c);

    Recital* FindRecital(const std::string& key);
    Outfit* FindOutfitByKey(const std::string& key);
    Outfit* FindOutfitById(const std::string& id);

    IGameAdapter& game_;
    const Settings& settings_;
    CharacterData& data_;
    RecitalRecorder recorder_;
    RecitalRunner runner_;
    Maintainer maintainer_;
    bool paused_ = false;
    double lastVoiceCast_ = -1e9;
    // Suppresses the game's own cast/consume event for an action Tinvaak just recorded.
    FormRef lastRecordedForm_;
    double lastRecordedAt_ = -1e9;
};

[[nodiscard]] std::string TitleCase(std::string s);

}  // namespace tvk
