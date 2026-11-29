// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/controller.h"

#include <windows.h>

#include "core/model/keys.h"
#include "core/vocab/alias_rules.h"
#include "core/text/normalize.h"
#include "plugin/hud.h"
#include "plugin/player_update_hook.h"
#include "plugin/test_mode.h"
#include "plugin/ui.h"
#include "plugin/util.h"
#include "plugin/vocab_builder.h"

namespace tvk::plugin {

namespace {

constexpr double kSignatureCheckSec = 5.0;
constexpr std::string_view kRefreshMenus[] = { "MagicMenu", "InventoryMenu", "Book Menu", "StatsMenu", "FavoritesMenu",
                                               "ContainerMenu", "BarterMenu", "GiftMenu", "Crafting Menu" };

std::filesystem::path RealPluginHome()
{
    // Resolve our own DLL to its real path, so the listener and models are found even if the
    // child process doesn't see MO2's virtual file system.
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&RealPluginHome), &self);
    wchar_t buf[MAX_PATH * 2]{};
    GetModuleFileNameW(self, buf, static_cast<DWORD>(std::size(buf)));
    std::filesystem::path dll(buf);
    HANDLE f = CreateFileW(dll.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        wchar_t real[MAX_PATH * 2]{};
        const DWORD n = GetFinalPathNameByHandleW(f, real, static_cast<DWORD>(std::size(real)), FILE_NAME_NORMALIZED);
        CloseHandle(f);
        if (n > 0 && n < std::size(real)) {
            std::wstring s(real, n);
            if (s.starts_with(L"\\\\?\\UNC\\")) s = L"\\\\" + s.substr(8);
            else if (s.starts_with(L"\\\\?\\")) s = s.substr(4);
            dll = s;
        }
    }
    return dll.parent_path() / "Tinvaak";
}

std::int64_t UnixMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

constexpr double kSettingsSaveDelaySec = 0.75;

// Work that changes the game (equip, cast, drink, wear) runs on the player update, the main
// thread, when the hook is in (after the next frame's update if the game is paused). SKSE tasks
// run on job threads on 1.6.1170: an equip from one crashed in the game's equip code, and others
// equipped a weapon without attaching its model.
void RunGameWork(std::function<void()> fn)
{
    if (PlayerUpdateHookInstalled()) RunOnPlayerUpdate(std::move(fn));
    else RunOnGameThread(std::move(fn));
}

// The settings the vocabulary and matcher depend on: everything except the HUD, the microphone,
// listening mode and keys, and developer options.
std::string VocabSettingsKey(const Settings& s)
{
    auto j = nlohmann::json(s);
    for (const char* k : { "hud", "micDevice", "mode", "vadSensitivity", "pushToTalk", "mute", "dev", "voiceEnabled",
                           "inferenceThreads", "modelId", "maintain" }) {
        j.erase(k);
    }
    return j.dump();
}

}  // namespace

double SteadySeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Controller& Controller::Get()
{
    static Controller c;
    return c;
}

// ---------------------------------------------------------------- lifecycle

void Controller::OnPluginLoad()
{
    if (auto dir = SKSE::log::log_directory()) {
        paths_.skseLogDir = *dir;
    }
    paths_.userDir = paths_.skseLogDir / "Tinvaak";
    paths_.pluginHome = RealPluginHome();
    logs::info("user data: {}", paths_.userDir.string());
    logs::info("plugin home: {}", paths_.pluginHome.string());
    LoadFiles();
    executor_ = std::make_unique<Executor>(game_, settings_, data_);
    executor_->onNote = [this](const std::string& note) { ShowHud(note, true); };
    game_.onNotify = [this](const std::string& text) { ShowHud(text, true); };
    supervisor_.onMessage = [this](const ipc::Message& m) {
        if (const auto* u = std::get_if<ipc::Utterance>(&m)) {
            HandleUtterance(*u);
        } else if (const auto* l = std::get_if<ipc::Level>(&m)) {
            micLevel_ = l->rms;
            speechActive_ = l->speech;
        } else if (const auto* t = std::get_if<ipc::TeachResult>(&m)) {
            RunOnGameThread([this, result = *t] { OnTeachResult(result); });
        } else if (const auto* tt = std::get_if<ipc::TeachTake>(&m)) {
            RunOnGameThread([this, take = *tt] { OnTeachTake(take); });
        } else if (const auto* d = std::get_if<ipc::Devices>(&m)) {
            auto names = d->names;
            RunOnGameThread([this, names] { devices_ = names; });
        } else if (const auto* e = std::get_if<ipc::Error>(&m)) {
            logs::warn("listener error [{}]: {}", e->code, e->text);
            auto text = e->text;
            auto code = e->code;
            RunOnGameThread([this, code, text] {
                if (code == "mic") ShowHud("Microphone: " + text, false);
            });
        } else if (const auto* ms = std::get_if<ipc::MicStatus>(&m)) {
            {
                std::lock_guard lock(micMutex_);
                micProblem_ = ms->ok ? std::string{} : ms->text;
            }
            if (ms->ok) {
                logs::info("microphone: sound again");
                RunOnGameThread([this] { ShowHud("Microphone working", true); });
            } else {
                logs::warn("microphone {}", ms->text);
                auto text = ms->text;
                RunOnGameThread([this, text] { ShowHud("Microphone " + text, false); });
            }
        }
    };
    supervisor_.onReady = [this] {
        {
            // A new listener reports the microphone afresh.
            std::lock_guard lock(micMutex_);
            micProblem_.clear();
        }
        // Runs on the supervisor thread: hand the current state to the new listener.
        if (auto snap = Vocab()) {
            auto phrases = snap->vocab->BiasPhrases();
            for (auto& w : snap->words.AllForms()) phrases.push_back(w);
            supervisor_.Send(ipc::SetVocabulary{ snap->vocab->generation, phrases });
        }
        RunOnGameThread([this] { UpdateListening(true); });
    };
}

void Controller::LoadFiles()
{
    std::string err;
    if (auto j = persist::ReadJsonFile(paths_.userDir / "settings.json", &err)) {
        settings_ = j->get<Settings>();
    } else {
        logs::info("no settings.json yet; using defaults");
        persist::WriteFileAtomic(paths_.userDir / "settings.json", nlohmann::json(settings_).dump(2));
    }
    if (auto j = persist::ReadJsonFile(paths_.userDir / "aliases.json")) {
        aliases_ = persist::AliasesFromJson(*j);
    }
    if (auto j = persist::ReadJsonFile(paths_.userDir / "library.json")) {
        library_ = j->get<persist::Library>();
    }
    vocabSettingsKey_ = VocabSettingsKey(settings_);
}

void Controller::OnDataLoaded()
{
    Ui::Register();
    Hud::Register();
    StartListener();
    StartTimer();
}

void Controller::StartListener()
{
    if (!settings_.voiceEnabled) {
        logs::info("voice disabled in settings");
        return;
    }
    ListenerConfig cfg;
    cfg.exe = paths_.pluginHome / "TinvaakListener.exe";
    cfg.modelsDir = paths_.pluginHome / "models";
    cfg.logDir = paths_.skseLogDir;
    cfg.modelId = settings_.modelId;
    cfg.threads = settings_.inferenceThreads;
    cfg.device = settings_.micDevice;
    supervisor_.Start(cfg);
}

void Controller::RestartListener()
{
    if (supervisor_.GetState() == Supervisor::State::Stopped) {
        StartListener();
    } else {
        supervisor_.Restart();
    }
}

void Controller::StartTimer()
{
    if (timerRunning_.exchange(true)) return;
    lastTick_ = std::chrono::steady_clock::now();
    timer_ = std::thread([this] {
        while (timerRunning_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
            if (tickQueued_.exchange(true)) continue;
            RunOnGameThread([this] {
                Tick();
                tickQueued_ = false;
            });
        }
    });
    timer_.detach();
}

void Controller::OnGameLoaded()
{
    gameLoaded_ = true;
    game_.CancelSequences();
    executor_->Maintain().Reset();
    ledgerNeedsIds_ = true;
    loadedAt_ = game_.Now();
    MarkVocabularyDirty();
    UpdateListening(true);
    TestMode::Get().OnGameLoaded();
}

void Controller::OnNewGame()
{
    data_.Clear();
    OnGameLoaded();
}

void Controller::OnRevert()
{
    data_.Clear();
    executor_->Recorder().Cancel();
    gameLoaded_ = false;
}

void Controller::OnMenu(std::string_view menu, bool opening)
{
    if (!opening && std::ranges::find(kRefreshMenus, menu) != std::end(kRefreshMenus)) {
        MarkVocabularyDirty();
    }
    if (menu == RE::MainMenu::MENU_NAME && opening) {
        gameLoaded_ = false;
        TestMode::Get().OnMainMenu();
    }
    std::uint32_t bit = 0;
    if (menu == RE::MainMenu::MENU_NAME) bit = 1;
    else if (menu == RE::LoadingMenu::MENU_NAME) bit = 2;
    else if (menu == RE::CreditsMenu::MENU_NAME) bit = 4;
    if (bit != 0) {
        if (opening) hidingMenus_.fetch_or(bit);
        else hidingMenus_.fetch_and(~bit);
    }
    UpdateListening();
}

void Controller::OnPlayerSpellCast(RE::FormID spellId)
{
    TestMode::Get().OnSpellCast(spellId);
    auto* form = RE::TESForm::LookupByID(spellId);
    if (!form) return;
    executor_->OnPlayerCast(ToRef(form), NameOf(form));
}

void Controller::OnPlayerEquip(RE::FormID objectId, bool equipped)
{
    if (!equipped) return;
    auto* form = RE::TESForm::LookupByID(objectId);
    if (auto* alch = form ? form->As<RE::AlchemyItem>() : nullptr; alch && !alch->IsPoison()) {
        executor_->OnPlayerConsumed(ToRef(alch), NameOf(alch));
    }
}

void Controller::OnPlayerContainerChanged() { MarkVocabularyDirty(); }

InputDevice Controller::DeviceOf(RE::INPUT_DEVICE device)
{
    switch (static_cast<int>(device)) {
    case RE::INPUT_DEVICE::kKeyboard: return InputDevice::Keyboard;
    case RE::INPUT_DEVICE::kMouse: return InputDevice::Mouse;
    case RE::INPUT_DEVICE::kGamepad: return InputDevice::Gamepad;
    default:
        if (REL::Module::IsVR()) {
            // VR controllers: odd = primary (right), even = secondary (left) in the VR enum.
            const int v = static_cast<int>(device);
            if (v >= 3 && v <= 8) return (v % 2 == 1) ? InputDevice::VrRight : InputDevice::VrLeft;
        }
        return InputDevice::None;
    }
}

bool Controller::CaptureBindingInput(RE::INPUT_DEVICE device, std::uint32_t code, bool down)
{
    Binding* target = capture_.load();
    if (!target) return false;
    const Binding pressed{ DeviceOf(device), code };
    if (!pressed.Bound()) return false;
    const bool keyboard = pressed.device == InputDevice::Keyboard;
    const bool clears = keyboard && (code == kKeyDelete || code == kKeyBackspace);
    if (!clears && !(keyboard && code == kKeyEscape) && !Bindable(pressed)) {
        return false;  // left and right clicks still work the menu, so the button can cancel
    }
    if (!down) return true;
    if (capture_.exchange(nullptr) != target) return true;
    if (keyboard && code == kKeyEscape) return true;  // cancelled
    *target = clears ? Binding{} : pressed;
    logs::info("bound {}", KeyName(*target));
    SettingsChanged();
    return true;
}

void Controller::OnButton(RE::INPUT_DEVICE device, std::uint32_t code, bool down)
{
    OnBinding(Binding{ DeviceOf(device), code }, down);
}

void Controller::OnBinding(const Binding& b, bool down)
{
    if (!b.Bound()) return;
    if (settings_.mute.Bound() && b == settings_.mute && down) {
        muted_ = !muted_;
        ShowHud(muted_ ? "Muted" : "Listening", true);
        UpdateListening();
    }
    if (settings_.mode == ListenMode::PushToTalk && settings_.pushToTalk.Bound() && b == settings_.pushToTalk) {
        if (settings_.pushToTalkToggle) {
            // Toggle: each press turns listening on or off; while on, it listens like open mic.
            if (down) {
                pttHeld_ = !pttHeld_;
                ShowHud(pttHeld_ ? "Listening" : "Stopped listening", true);
                UpdateListening();
            }
        } else if (pttHeld_ != down) {
            pttHeld_ = down;
            supervisor_.Send(ipc::PushToTalk{ down });
        }
    }
}

// ---------------------------------------------------------------- recognition

std::shared_ptr<const VocabSnapshot> Controller::Vocab() const
{
    std::lock_guard lock(vocabMutex_);
    return vocab_;
}

void Controller::HandleUtterance(const ipc::Utterance& u)
{
    lastUtteranceAt_ = SteadySeconds();
    auto snap = Vocab();
    if (!snap) return;
    std::vector<Hypothesis> hyps;
    for (const auto& h : u.hypotheses) hyps.push_back({ h.text, h.confidence });
    if (hyps.empty()) return;
    auto ms = snap->match;
    ms.pushToTalk = u.source == "ptt";
    ms.onlyResume = paused_;
    const auto result = Match(hyps, *snap->vocab, snap->words, ms);
    const auto key = UnixMs();
    log_.Add(MakeLogEntry(key, hyps, result, u.latencyMs, u.source));
    {
        // The decision and its runner-up, so a miss can be read from Tinvaak.log afterwards.
        std::string heard;
        for (const auto& h : hyps) heard += std::format("{}\"{}\"", heard.empty() ? "" : " | ", h.text);
        std::string why = result.accepted ? std::string("accepted") : "rejected (" + result.reason + ")";
        if (!result.top.empty()) why += std::format(": {} {:.2f}", result.top[0].command.Describe(), result.top[0].score);
        if (result.top.size() > 1) why += std::format(", next {} {:.2f}", result.top[1].command.Describe(), result.top[1].score);
        logs::info("heard {} -> {}", heard, why);
    }
    if (result.accepted) {
        ExecuteOnGameThread(*result.command, key);
    } else if (u.source == "ptt" || (!result.top.empty() && result.score > ms.acceptThreshold - 0.12)) {
        // Near misses get a short note; plain chatter stays silent.
        RunOnGameThread([this] { ShowHud("Didn't catch that", false); });
    }
}

void Controller::ExecuteOnGameThread(Command command, std::int64_t logKey)
{
    RunGameWork([this, command = std::move(command), logKey] {
        const auto r = executor_->Execute(command);
        paused_ = executor_->ListeningPaused();
        if (!r.hud.empty()) ShowHud(r.hud, r.ok);
        log_.SetResult(logKey, (r.ok ? "ok: " : "failed: ") + r.hud);
        if (r.vocabularyChanged) MarkVocabularyDirty();
        TestMode::Get().OnCommandResult(command, r);
    });
}

void Controller::InjectText(const std::string& text, const std::string& source, std::function<void(ExecResult)> done)
{
    auto snap = Vocab();
    if (!snap) {
        done({ false, "No vocabulary yet", false });
        return;
    }
    auto ms = snap->match;
    ms.onlyResume = paused_;
    const std::vector<Hypothesis> hyps{ { text, 1.0f } };
    const auto result = Match(hyps, *snap->vocab, snap->words, ms);
    const auto key = UnixMs();
    log_.Add(MakeLogEntry(key, hyps, result, 0.0, source));
    if (!result.accepted) {
        done({ false, "rejected: " + result.reason, false });
        return;
    }
    // Run like a spoken command: on the player update.
    RunGameWork([this, command = *result.command, key, done = std::move(done)] {
        const auto r = executor_->Execute(command);
        paused_ = executor_->ListeningPaused();
        if (!r.hud.empty()) ShowHud(r.hud, r.ok);
        log_.SetResult(key, (r.ok ? "ok: " : "failed: ") + r.hud);
        if (r.vocabularyChanged) MarkVocabularyDirty();
        done(r);
    });
}

double Controller::LastUtteranceAgo() const { return SteadySeconds() - lastUtteranceAt_.load(); }

// ---------------------------------------------------------------- tick

void Controller::Tick()
{
    if (settingsDirty_ && SteadySeconds() >= settingsSaveAt_) FlushSettings();
    game_.SetShoutHolds(settings_.dev.shoutHold2Sec, settings_.dev.shoutHold3Sec);
    game_.SetShoutViaInput(settings_.dev.shoutViaInput);
    // The game work of the tick (held inputs, concentration, recital steps) runs on the player
    // update, one batch at a time; while the game is paused it waits there.
    if (!gameWorkQueued_.exchange(true)) {
        RunGameWork([this] {
            const auto now = std::chrono::steady_clock::now();
            const double dt = std::chrono::duration<double>(now - lastTick_).count();
            lastTick_ = now;
            game_.Tick(dt);
            if (gameLoaded_ && Player()) executor_->Tick();
            gameWorkQueued_ = false;
        });
    }
    if (gameLoaded_ && Player()) {
        if (ledgerNeedsIds_) ReidentifyLedger();
        const double t = game_.Now();
        if (vocabDirty_ || t - lastSignatureCheck_ > kSignatureCheckSec) {
            lastSignatureCheck_ = t;
            const auto sig = VocabularySignature(game_, settings_, data_, aliases_);
            if (vocabDirty_ || sig != vocabSignature_) {
                vocabSignature_ = sig;
                vocabDirty_ = false;
                RebuildVocabulary();
            }
        }
    }
    if (levelMeterOn_ && SteadySeconds() > levelMeterUntil_) {
        levelMeterOn_ = false;
        supervisor_.Send(ipc::SetLevelMeter{ false });
    }
    UpdateListening();
    TestMode::Get().Tick();
}

void Controller::RebuildVocabulary()
{
    const double t0 = SteadySeconds();
    auto vocab = BuildVocabulary(game_, settings_, data_, aliases_, ++generation_);
    auto snap = std::make_shared<VocabSnapshot>();
    snap->words = settings_.words;
    snap->match.acceptThreshold = settings_.acceptThreshold;
    snap->match.margin = settings_.margin;
    snap->vocab = vocab;
    auto phrases = vocab->BiasPhrases();
    for (auto& w : settings_.words.AllForms()) phrases.push_back(w);
    {
        std::lock_guard lock(vocabMutex_);
        vocab_ = snap;
    }
    // The 5 s check often rebuilds an identical vocabulary (a mod's token items come and go):
    // then the listener, the log and vocabulary.json are left alone.
    std::string content;
    for (const auto& e : vocab->Entries()) {
        content += e.key;
        content += '|';
        content += std::to_string(e.handle);
        for (const auto& s : e.spoken) {
            content += '|';
            content += s;
        }
        content += ';';
    }
    for (const auto& p : phrases) {
        content += p;
        content += '|';
    }
    const auto hash = std::hash<std::string>{}(content);
    if (hash == vocabContentHash_) return;
    vocabContentHash_ = hash;
    supervisor_.Send(ipc::SetVocabulary{ generation_, phrases });
    logs::info("vocabulary {}: {} entries, {} phrases, {} clashes ({:.1f} ms)", generation_, vocab->Entries().size(),
               phrases.size(), vocab->Clashes().size(), (SteadySeconds() - t0) * 1000.0);
    WriteVocabularyFile(*vocab);
}

void Controller::WriteVocabularyFile(const Vocabulary& vocab)
{
    // What this character can say, in the recognition harness's format, for
    // tools/make_voice_test.py (a voice test built from your own spells and items).
    nlohmann::json entries = nlohmann::json::array();
    for (const auto& e : vocab.Entries()) {
        nlohmann::json j{ { "kind", ToString(e.kind) }, { "display", e.display }, { "key", e.key }, { "spoken", e.spoken } };
        if (e.form.Valid()) j["form"] = e.form;
        if (e.words) j["words"] = e.words;
        if (e.twoHanded) j["twoHanded"] = true;
        if (e.concentration) j["concentration"] = *e.concentration;
        if (!e.extraForms.empty()) j["extraForms"] = e.extraForms;
        if (!e.weakForms.empty()) j["weakForms"] = e.weakForms;
        entries.push_back(std::move(j));
    }
    persist::WriteFileAtomic(paths_.userDir / "vocabulary.json", entries.dump(1));
}

void Controller::UpdateListening(bool force)
{
    // Never listen in menus, the console, dialogue, or while the game is paused.
    const char* reason = nullptr;
    if (!settings_.voiceEnabled) {
        reason = "voice is off";
    } else if (!gameLoaded_) {
        reason = "no game loaded";
    } else if (muted_) {
        reason = "muted";
    } else if (auto* ui = RE::UI::GetSingleton()) {
        if (ui->GameIsPaused()) reason = "game paused";
        else if (ui->IsMenuOpen(RE::Console::MENU_NAME)) reason = "console open";
        else if (ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) reason = "in dialogue";
        else if (ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) reason = "loading";
        else if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) reason = "main menu";
    }
    if (!reason) {
        if (auto* p = Player(); !p || p->IsDead()) reason = "no living player";
    }
    const bool toggle = settings_.mode == ListenMode::PushToTalk && settings_.pushToTalkToggle;
    if (toggle != lastToggle_) {
        lastToggle_ = toggle;  // switching between hold and toggle starts with the key up / listening off
        pttHeld_ = false;
    }
    if (!reason && toggle && !pttHeld_) reason = "toggled off";
    const bool active = reason == nullptr;
    if (const std::string now = reason ? reason : ""; now != listeningReason_) {
        logs::info("listening: {}", active ? std::string("on") : "off (" + now + ")");
        listeningReason_ = now;
    }
    const bool ptt = settings_.mode == ListenMode::PushToTalk && !toggle;
    listeningActive_ = active;
    if (!force && sentListening_ && active == lastActive_ && ptt == lastPtt_ && settings_.vadSensitivity == lastSensitivity_) {
        return;
    }
    if (supervisor_.Send(ipc::SetListening{ ptt, active, settings_.vadSensitivity })) {
        sentListening_ = true;
        lastActive_ = active;
        lastPtt_ = ptt;
        lastSensitivity_ = settings_.vadSensitivity;
    }
}

void Controller::ReidentifyLedger()
{
    // After a load, tokens are unknown. Match each saved instance to the live effect from the
    // same source whose elapsed time is the saved one plus the game time since the load. The
    // loaded effects can appear a few ticks after the load message, so keep trying for a while.
    constexpr double kGiveUpSec = 10.0;
    const double sinceLoad = game_.Now() - loadedAt_;
    bool missing = false;
    for (auto& [id, run] : data_.ledger.MutableRuns()) {
        for (auto& entry : run.entries) {
            if (entry.instances.empty()) continue;
            const auto live = game_.GetEffectsFrom(entry.source);
            for (auto& inst : entry.instances) {
                if (inst.token != 0) continue;
                for (const auto& l : live) {
                    if (std::abs(l.elapsed - (inst.elapsed + static_cast<float>(sinceLoad))) < 1.0f) {
                        inst.token = l.token;
                        inst.elapsed = l.elapsed;
                        break;
                    }
                }
                if (inst.token == 0) missing = true;
            }
        }
    }
    if (!missing || sinceLoad > kGiveUpSec) {
        ledgerNeedsIds_ = false;
        if (missing) logs::warn("undo ledger: some effects were not found after the load");
    }
}

// ---------------------------------------------------------------- UI helpers

void Controller::ShowHud(const std::string& text, bool ok, bool sticky)
{
    if (text.empty()) return;
    {
        std::lock_guard lock(hudMutex_);
        hud_.line = text;
        hud_.ok = ok;
        hud_.sticky = sticky;
        hud_.shownAt = SteadySeconds();
    }
    logs::info("HUD: {}", text);
    // Without the overlay this is a game notification; "Result line" off turns those off too.
    if (settings_.hud.line.show || sticky) Hud::Show(text, ok);
}

HudState Controller::Hud() const
{
    std::lock_guard lock(hudMutex_);
    return hud_;
}

void Controller::RequestLevelMeter()
{
    levelMeterUntil_ = SteadySeconds() + 1.0;
    if (!levelMeterOn_) {
        levelMeterOn_ = supervisor_.Send(ipc::SetLevelMeter{ true });
    }
}

void Controller::RequestDevices() { supervisor_.Send(ipc::ListDevices{}); }

// ---------------------------------------------------------------- Teach

namespace {

std::string TitleCase(std::string_view normalized)
{
    std::string out(normalized);
    bool start = true;
    for (auto& ch : out) {
        if (start && ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
        start = ch == ' ';
    }
    return out;
}

}  // namespace

void Controller::StartTeach(const std::string& key)
{
    auto snap = Vocab();
    const auto* e = snap ? snap->vocab->Find(key) : nullptr;
    if (!e) return;
    TeachSession s;
    s.label = e->display;
    const auto say = e->kind == EntryKind::Dovahzul && !e->extraForms.empty() ? TitleCase(e->extraForms.front()) : e->display;
    s.steps.push_back({ key, say });
    std::lock_guard lock(teachMutex_);
    teach_ = std::move(s);
    SendTeachStep();
}

void Controller::StartShoutTeach(const std::string& shoutKey)
{
    auto snap = Vocab();
    if (!snap) return;
    TeachSession s;
    std::vector<const VocabEntry*> words;
    for (const auto& e : snap->vocab->Entries()) {
        if (e.kind == EntryKind::Dovahzul && e.key.starts_with(shoutKey + "#") && !e.extraForms.empty()) words.push_back(&e);
        if (e.key == shoutKey) s.label = e.display;
    }
    std::ranges::sort(words, [](const VocabEntry* a, const VocabEntry* b) { return a->words < b->words; });
    for (const auto* w : words) s.steps.push_back({ w->key, TitleCase(w->extraForms.front()) });
    if (s.steps.empty()) {
        ShowHud("Teach: no words of " + s.label + " unlocked yet", false);
        return;
    }
    std::lock_guard lock(teachMutex_);
    teach_ = std::move(s);
    SendTeachStep();
}

void Controller::SendTeachStep()
{
    const auto& step = teach_->steps[teach_->index];
    if (!supervisor_.Send(ipc::TeachStart{ step.key, teach_->takes })) {
        teach_.reset();
        ShowHud("Teach needs the listener running", false);
        return;
    }
    const auto part = teach_->steps.size() > 1 ? std::format(" (part {} of {})", teach_->index + 1, teach_->steps.size()) : "";
    ShowHud(std::format("Teach: say \"{}\" {} times{}", step.say, teach_->takes, part), true, true);
}

void Controller::CancelTeach()
{
    std::lock_guard lock(teachMutex_);
    if (!teach_) return;
    teach_.reset();
    supervisor_.Send(ipc::TeachStart{ "", 0 });
    ShowHud("Teach cancelled", true);
}

bool Controller::Teaching() const
{
    std::lock_guard lock(teachMutex_);
    return teach_.has_value();
}

void Controller::OnTeachTake(const ipc::TeachTake& t)
{
    std::lock_guard lock(teachMutex_);
    if (!teach_ || teach_->steps[teach_->index].key != t.key) return;
    const auto& say = teach_->steps[teach_->index].say;
    if (t.take < t.of) {
        ShowHud(std::format("Heard \"{}\" ({} of {}). Again: \"{}\"", text::Normalize(t.text), t.take, t.of, say), true, true);
    } else {
        ShowHud(std::format("Heard \"{}\" ({} of {})", text::Normalize(t.text), t.take, t.of), true, true);
    }
}

void Controller::OnTeachResult(const ipc::TeachResult& r)
{
    std::lock_guard lock(teachMutex_);
    if (!teach_ || teach_->steps[teach_->index].key != r.key) return;
    if (!r.ok) {
        ShowHud("Teach stopped: " + (r.error.empty() ? std::string("nothing heard") : r.error), false);
        teach_.reset();
        return;
    }
    teach_->learned += LearnAliases(r.key, r.transcripts, teach_->skipped);
    if (++teach_->index < teach_->steps.size()) {
        SendTeachStep();
        return;
    }
    std::string summary = std::format("Learned {} way{} to say {}", teach_->learned, teach_->learned == 1 ? "" : "s", teach_->label);
    if (!teach_->skipped.empty()) summary += std::format("; skipped {} ({})", teach_->skipped.size(), teach_->skipped.front());
    logs::info("teach {}: {}", teach_->label, summary);
    ShowHud(summary, teach_->learned > 0);
    teach_.reset();
}

int Controller::LearnAliases(const std::string& key, const std::vector<std::string>& heard, std::vector<std::string>& skipped)
{
    auto snap = Vocab();
    if (!snap) return 0;
    int added = 0;
    {
        auto& list = aliases_[key];
        const auto* entry = snap->vocab->Find(key);
        for (const auto& text : heard) {
            const auto alias = AliasText(text, snap->words);
            if (alias.empty() || std::ranges::find(list, alias) != list.end()) continue;
            if (entry && std::ranges::find(entry->spoken, alias) != entry->spoken.end()) continue;  // already says it
            if (auto problem = AliasProblem(text, key, *snap->vocab, snap->words); !problem.empty()) {
                skipped.push_back(problem);
                logs::info("not learned for {}: {}", key, problem);
                continue;
            }
            list.push_back(alias);
            ++added;
            logs::info("learned \"{}\" for {}", alias, key);
        }
        if (list.empty()) aliases_.erase(key);
    }
    if (added > 0) {
        SaveAliases();
        MarkVocabularyDirty();
    }
    return added;
}

std::string Controller::LearnFromHeard(const std::string& key, const std::vector<std::string>& heard)
{
    auto snap = Vocab();
    const auto* e = snap ? snap->vocab->Find(key) : nullptr;
    const std::string name = e ? e->display : key;
    std::vector<std::string> skipped;
    const int added = LearnAliases(key, heard, skipped);
    std::string summary = added > 0 ? std::format("Learned {} way{} to say {}", added, added == 1 ? "" : "s", name)
                                    : "Nothing new learned for " + name;
    if (!skipped.empty()) summary += " (" + skipped.front() + ")";
    ShowHud(summary, added > 0);
    return summary;
}

void Controller::SettingsChanged()
{
    settingsSaveAt_ = SteadySeconds() + kSettingsSaveDelaySec;
    settingsDirty_ = true;
}

void Controller::FlushSettings()
{
    std::lock_guard lock(settingsFileMutex_);
    if (!settingsDirty_.exchange(false)) return;
    persist::WriteFileAtomic(paths_.userDir / "settings.json", nlohmann::json(settings_).dump(2));
    // Listening mode and sensitivity reach the listener on the next tick; the vocabulary is
    // rebuilt only when something it depends on changed (not for the HUD or the microphone).
    if (auto key = VocabSettingsKey(settings_); key != vocabSettingsKey_) {
        vocabSettingsKey_ = std::move(key);
        MarkVocabularyDirty();
    }
}

std::string Controller::MicProblem() const
{
    std::lock_guard lock(micMutex_);
    return micProblem_;
}

void Controller::SaveAliases() { persist::WriteFileAtomic(paths_.userDir / "aliases.json", persist::AliasesToJson(aliases_).dump(2)); }

void Controller::SaveLibrary() { persist::WriteFileAtomic(paths_.userDir / "library.json", nlohmann::json(library_).dump(2)); }

void Controller::ExportLog()
{
    const auto file = paths_.userDir / "recognition-log.txt";
    persist::WriteFileAtomic(file, log_.Export());
    ShowHud("Log exported to " + file.string(), true);
}

// ---------------------------------------------------------------- co-save

void Controller::Save(SKSE::SerializationInterface* intfc)
{
    // Refresh elapsed times so instances can be found again after the load.
    for (auto& [id, run] : data_.ledger.MutableRuns()) {
        for (auto& entry : run.entries) {
            const auto live = game_.GetEffectsFrom(entry.source);
            std::vector<EffectInstance> still;
            for (const auto& inst : entry.instances) {
                for (const auto& l : live) {
                    if (inst.token != 0 && l.token == inst.token) {
                        still.push_back(l);
                        break;
                    }
                }
            }
            entry.instances = std::move(still);
        }
    }
    const auto character = persist::EncodeCharacter(data_);
    const auto ledger = persist::EncodeLedger(data_);
    if (!intfc->WriteRecord(persist::kRecordCharacter, persist::kCharacterVersion, character.data(),
                            static_cast<std::uint32_t>(character.size()))) {
        logs::error("co-save: could not write TVKR");
    }
    if (!intfc->WriteRecord(persist::kRecordLedger, persist::kLedgerVersion, ledger.data(), static_cast<std::uint32_t>(ledger.size()))) {
        logs::error("co-save: could not write TVKL");
    }
}

void Controller::Load(SKSE::SerializationInterface* intfc)
{
    data_.Clear();
    std::uint32_t type = 0, version = 0, length = 0;
    while (intfc->GetNextRecordInfo(type, version, length)) {
        std::string buf(length, '\0');
        if (length > 0 && intfc->ReadRecordData(buf.data(), length) != length) {
            logs::error("co-save: short record");
            continue;
        }
        std::string err;
        if (type == persist::kRecordCharacter) {
            if (!persist::DecodeCharacter(buf, version, data_, &err)) logs::error("co-save TVKR: {}", err);
        } else if (type == persist::kRecordLedger) {
            if (!persist::DecodeLedger(buf, version, data_, &err)) logs::error("co-save TVKL: {}", err);
        }
    }
    logs::info("co-save: {} recitals, {} outfits, {} maintained spells, {} undo runs", data_.recitals.size(), data_.outfits.size(),
               data_.maintained.size(), data_.ledger.Runs().size());
    MarkVocabularyDirty();
}

}  // namespace tvk::plugin
