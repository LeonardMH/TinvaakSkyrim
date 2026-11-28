// SPDX-License-Identifier: MIT
// The plugin's center: settings, character data, vocabulary, matching, execution, listening
// state and the 30 Hz tick.
#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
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
    double shownAt = -1e9;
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

    // Recognition (any thread)
    void HandleUtterance(const ipc::Utterance& u);
    // Text as if the recognizer heard it (tests, the menu's try box). Game thread.
    ExecResult InjectText(const std::string& text, const std::string& source = "test");

    // State for the UI and tests
    Settings& GetSettings() { return settings_; }
    void SettingsChanged();  // apply and save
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
    [[nodiscard]] float MicLevel() const noexcept { return micLevel_; }
    [[nodiscard]] bool SpeechActive() const noexcept { return speechActive_; }
    [[nodiscard]] double LastUtteranceAgo() const;
    [[nodiscard]] const std::vector<std::string>& Devices() const { return devices_; }

    void ShowHud(const std::string& text, bool ok = true);
    void RebuildVocabulary();       // game thread
    void MarkVocabularyDirty() { vocabDirty_ = true; }
    void RequestLevelMeter();       // the General page is showing
    void RequestDevices();
    void StartTeach(const std::string& key);
    void BeginCaptureBinding(Binding* target) { capture_ = target; }
    [[nodiscard]] bool CapturingBinding() const { return capture_ != nullptr; }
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
    std::uint64_t vocabSignature_ = 0;
    double lastSignatureCheck_ = 0.0;
    bool vocabDirty_ = true;

    mutable std::mutex hudMutex_;
    HudState hud_;

    std::atomic<bool> listeningActive_{ false };
    std::atomic<bool> pttHeld_{ false };
    std::atomic<bool> muted_{ false };
    std::atomic<bool> paused_{ false };
    std::atomic<float> micLevel_{ 0.0f };
    std::atomic<bool> speechActive_{ false };
    std::atomic<double> lastUtteranceAt_{ -1e9 };
    bool gameLoaded_ = false;
    bool sentListening_ = false;
    bool lastActive_ = false;
    bool lastPtt_ = false;
    float lastSensitivity_ = -1.0f;
    double levelMeterUntil_ = 0.0;
    bool levelMeterOn_ = false;
    bool ledgerNeedsIds_ = false;
    double loadedAt_ = 0.0;  // game clock at the last load, for matching the ledger's saved effects
    std::vector<std::string> devices_;
    Binding* capture_ = nullptr;

    std::thread timer_;
    std::atomic<bool> timerRunning_{ false };
    std::atomic<bool> tickQueued_{ false };
    std::chrono::steady_clock::time_point lastTick_{};
};

[[nodiscard]] double SteadySeconds();

}  // namespace tvk::plugin
