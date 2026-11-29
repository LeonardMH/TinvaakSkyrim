// SPDX-License-Identifier: MIT
// The plugin's center: settings, character data, vocabulary, matching, execution, listening
// state and the 30 Hz tick.
#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/exec/executor.h"
#include "core/log/recognition_log.h"
#include "core/match/matcher.h"
#include "core/model/settings.h"
#include "core/persist/persist.h"
#include "plugin/re_adapter.h"
#include "plugin/supervisor.h"
#include "shared/ipc/messages.h"

namespace tvk::plugin {

struct Paths {
    std::filesystem::path skseLogDir;   // My Games\...\SKSE
    std::filesystem::path userDir;      // ...\SKSE\Tinvaak
    std::filesystem::path pluginHome;   // Data\SKSE\Plugins\Tinvaak (real path, outside MO2's VFS)
};

struct VocabSnapshot {
    std::shared_ptr<const Vocabulary> vocab;
    CommandWords words;
    MatchSettings match;
};

struct HudState {
    std::string line;
    bool ok = true;
    bool sticky = false;  // stays until replaced (Teach prompts)
    double shownAt = -1e9;
};

// A Teach in progress: one name, or every word count of a shout, a few takes each.
struct TeachSession {
    struct Step {
        std::string key;
        std::string say;  // what to say, as shown on screen
    };
    std::string label;
    std::vector<Step> steps;
    std::size_t index = 0;
    int takes = 3;
    int learned = 0;
    std::vector<std::string> skipped;  // why, for the summary
};

class Controller {
public:
    static Controller& Get();

    // Lifecycle (game thread)
    void OnPluginLoad();
    void OnDataLoaded();
    void OnGameLoaded();
    void OnNewGame();
    void OnRevert();
    void OnMenu(std::string_view menu, bool opening);
    void OnPlayerSpellCast(RE::FormID spell);
    void OnPlayerEquip(RE::FormID object, bool equipped);
    void OnPlayerContainerChanged();
    void OnButton(RE::INPUT_DEVICE device, std::uint32_t code, bool down);
    void OnBinding(const Binding& b, bool down);  // a bound key or button went down or up

    // Recognition (any thread)
    void HandleUtterance(const ipc::Utterance& u);
    // Text as if the recognizer heard it (tests, the menu's try box). Game thread.
    // Matches at once; an accepted command runs on the player update like a spoken one, and
    // done(result) is called there (or at once when nothing matched).
    void InjectText(const std::string& text, const std::string& source, std::function<void(ExecResult)> done);

    // State for the UI and tests
    Settings& GetSettings() { return settings_; }
    // The menu changed settings_ in place (it takes effect at once). The file is written, and the
    // vocabulary rebuilt if a setting it depends on changed, once the edits pause; a slider being
    // dragged calls this every frame.
    void SettingsChanged();
    void FlushSettings();  // write pending changes now (the menu closed)
    AliasTable& Aliases() { return aliases_; }
    void SaveAliases();
    persist::Library& Library() { return library_; }
    void SaveLibrary();
    CharacterData& Data() { return data_; }
    Executor& Exec() { return *executor_; }
    GameAdapter& Game() { return game_; }
    Supervisor& Listener() { return supervisor_; }
    RecognitionLog& Log() { return log_; }
    const Paths& GetPaths() const { return paths_; }
    [[nodiscard]] std::shared_ptr<const VocabSnapshot> Vocab() const;
    [[nodiscard]] HudState Hud() const;
    [[nodiscard]] bool ListeningActive() const noexcept { return listeningActive_; }
    [[nodiscard]] bool PushToTalkHeld() const noexcept { return pttHeld_; }
    [[nodiscard]] bool Muted() const noexcept { return muted_; }
    // The game shows none of its own HUD: no game loaded yet, or the main menu, a loading screen
    // or the credits are up. The overlay hides too. Read from the render thread.
    [[nodiscard]] bool HudHidden() const noexcept { return !gameLoaded_ || hidingMenus_ != 0; }
    [[nodiscard]] float MicLevel() const noexcept { return micLevel_; }
    [[nodiscard]] bool SpeechActive() const noexcept { return speechActive_; }
    [[nodiscard]] double LastUtteranceAgo() const;
    [[nodiscard]] const std::vector<std::string>& Devices() const { return devices_; }
    // Why the microphone gives no sound ("muted in Windows or on the headset"), or empty.
    [[nodiscard]] std::string MicProblem() const;

    void ShowHud(const std::string& text, bool ok = true, bool sticky = false);
    void RebuildVocabulary();       // game thread
    void MarkVocabularyDirty() { vocabDirty_ = true; }
    void RequestLevelMeter();       // the General page is showing
    void RequestDevices();
    // Teach: say the name a few takes running; what the recognizer writes becomes aliases
    // (minus everyday words and the like, see AliasProblem). Works with the menu open.
    void StartTeach(const std::string& key);
    void StartShoutTeach(const std::string& shoutKey);  // every word count of that shout
    void CancelTeach();
    [[nodiscard]] bool Teaching() const;
    // "Meant…" on the Log page: what was heard becomes aliases of `key`. Returns a summary.
    std::string LearnFromHeard(const std::string& key, const std::vector<std::string>& heard);
    // Key binding from the menu. Keys come through SKSE Menu Framework's input callback, because
    // the game's own input events don't arrive while its menu is open.
    void BeginCaptureBinding(Binding* target) { capture_ = target; }
    void CancelCaptureBinding() { capture_ = nullptr; }
    [[nodiscard]] const Binding* CaptureTarget() const { return capture_.load(); }
    // Returns true if the input was used for a binding (and should go no further).
    bool CaptureBindingInput(RE::INPUT_DEVICE device, std::uint32_t code, bool down);
    [[nodiscard]] static InputDevice DeviceOf(RE::INPUT_DEVICE device);
    void RestartListener();
    void ExportLog();

    // Co-save
    void Save(SKSE::SerializationInterface* intfc);
    void Load(SKSE::SerializationInterface* intfc);

private:
    Controller() = default;
    void Tick();
    void StartTimer();
    void StartListener();
    void UpdateListening(bool force = false);
    void WriteVocabularyFile(const Vocabulary& vocab);
    void ExecuteOnGameThread(Command command, std::int64_t logKey);
    void ReidentifyLedger();
    void LoadFiles();

    Paths paths_;
    Settings settings_;
    AliasTable aliases_;
    persist::Library library_;
    CharacterData data_;
    GameAdapter game_;
    std::unique_ptr<Executor> executor_;
    Supervisor supervisor_;
    RecognitionLog log_;

    mutable std::mutex vocabMutex_;
    std::shared_ptr<const VocabSnapshot> vocab_;
    std::uint32_t generation_ = 0;
    std::size_t vocabContentHash_ = 0;
    std::uint64_t vocabSignature_ = 0;
    double lastSignatureCheck_ = 0.0;
    std::atomic<bool> vocabDirty_{ true };

    std::mutex settingsFileMutex_;
    std::atomic<bool> settingsDirty_{ false };
    std::atomic<double> settingsSaveAt_{ 0.0 };
    std::string vocabSettingsKey_;  // the settings the vocabulary depends on, as last built

    mutable std::mutex micMutex_;
    std::string micProblem_;

    mutable std::mutex teachMutex_;
    std::optional<TeachSession> teach_;
    void SendTeachStep();  // teachMutex_ held
    void OnTeachTake(const ipc::TeachTake& t);
    void OnTeachResult(const ipc::TeachResult& r);
    // Adds the safe ones of `heard` as aliases of `key`; returns how many were new, and why
    // others were skipped. Saves and rebuilds the vocabulary when any were added.
    int LearnAliases(const std::string& key, const std::vector<std::string>& heard, std::vector<std::string>& skipped);

    mutable std::mutex hudMutex_;
    HudState hud_;

    std::atomic<bool> listeningActive_{ false };
    std::atomic<bool> pttHeld_{ false };
    bool lastToggle_ = false;
    std::atomic<bool> muted_{ false };
    std::atomic<bool> paused_{ false };
    std::atomic<float> micLevel_{ 0.0f };
    std::atomic<bool> speechActive_{ false };
    std::atomic<double> lastUtteranceAt_{ -1e9 };
    std::atomic<bool> gameLoaded_{ false };
    std::atomic<std::uint32_t> hidingMenus_{ 0 };  // one bit each for the main menu, a loading screen, the credits
    bool sentListening_ = false;
    bool lastActive_ = false;
    bool lastPtt_ = false;
    float lastSensitivity_ = -1.0f;
    double levelMeterUntil_ = 0.0;
    bool levelMeterOn_ = false;
    bool ledgerNeedsIds_ = false;
    double loadedAt_ = 0.0;  // game clock at the last load, for matching the ledger's saved effects
    std::vector<std::string> devices_;
    std::atomic<Binding*> capture_{ nullptr };
    std::string listeningReason_ = "starting";  // why listening is off; empty when on

    std::thread timer_;
    std::atomic<bool> timerRunning_{ false };
    std::atomic<bool> tickQueued_{ false };
    std::chrono::steady_clock::time_point lastTick_{};
    std::atomic<bool> gameWorkQueued_{ false };
};

[[nodiscard]] double SteadySeconds();

}  // namespace tvk::plugin
