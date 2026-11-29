// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/test_mode.h"

#include <fstream>

#include "core/persist/persist.h"
#include "plugin/controller.h"
#include "plugin/player_update_hook.h"
#include "plugin/util.h"

namespace tvk::plugin {

namespace {

using json = nlohmann::json;

constexpr double kSettleSec = 3.0;
constexpr double kStepTimeoutSec = 60.0;
constexpr double kPhaseTimeoutSec = 180.0;

template <class T>
T* FindByName(const std::string& name, const std::string& plugin = {})
{
    auto* dh = RE::TESDataHandler::GetSingleton();
    if (!dh) return nullptr;
    T* fallback = nullptr;
    T* caseless = nullptr;
    for (auto* f : dh->GetFormArray<T>()) {
        if (!f) continue;
        if (NameOf(f) != name) {
            if (!caseless && IEquals(NameOf(f), name) && (plugin.empty() || IEquals(ToRef(f).plugin, plugin))) caseless = f;
            continue;
        }
        const auto ref = ToRef(f);
        if (!plugin.empty()) {
            if (IEquals(ref.plugin, plugin)) return f;
            continue;
        }
        if (IEquals(ref.plugin, "Skyrim.esm")) return f;
        if (!fallback) fallback = f;
    }
    return fallback ? fallback : caseless;
}

// Writes the names the fixture can use (localized names are not readable offline).
void DumpNames(const std::filesystem::path& file)
{
    auto* dh = RE::TESDataHandler::GetSingleton();
    if (!dh) return;
    json out = json::object();
    auto add = [&](const char* type, auto& array) {
        auto& list = out[type] = json::array();
        for (auto* f : array) {
            const auto name = NameOf(f);
            const auto ref = ToRef(f);
            if (!name.empty() && ref.Valid() && (IEquals(ref.plugin, "Skyrim.esm") || ref.plugin.starts_with("Apocalypse"))) {
                list.push_back(name + " = " + ref.Key());
            }
        }
    };
    add("spell", dh->GetFormArray<RE::SpellItem>());
    add("shout", dh->GetFormArray<RE::TESShout>());
    add("weapon", dh->GetFormArray<RE::TESObjectWEAP>());
    add("armor", dh->GetFormArray<RE::TESObjectARMO>());
    add("ammo", dh->GetFormArray<RE::TESAmmo>());
    add("alchemy", dh->GetFormArray<RE::AlchemyItem>());
    add("scroll", dh->GetFormArray<RE::ScrollItem>());
    add("light", dh->GetFormArray<RE::TESObjectLIGH>());
    add("word", dh->GetFormArray<RE::TESWordOfPower>());
    persist::WriteFileAtomic(file, out.dump(1));
}

// "spell:Fireball", "spell:Featherfall@Apocalypse - Magic of Skyrim.esp", or "Skyrim.esm|0x012FCD".
RE::TESForm* Resolve(const std::string& spec)
{
    if (spec.find('|') != std::string::npos && spec.find(':') == std::string::npos) {
        if (auto ref = FormRef::FromKey(spec)) return Lookup(*ref);
        return nullptr;
    }
    const auto colon = spec.find(':');
    if (colon == std::string::npos) return nullptr;
    const auto type = spec.substr(0, colon);
    auto name = spec.substr(colon + 1);
    std::string plugin;
    if (auto at = name.find('@'); at != std::string::npos) {
        plugin = name.substr(at + 1);
        name = name.substr(0, at);
    }
    if (type == "spell") {
        // Several spells share a name (NPC variants); the player's is the one a spell tome teaches.
        if (auto* dh = RE::TESDataHandler::GetSingleton()) {
            for (auto* book : dh->GetFormArray<RE::TESObjectBOOK>()) {
                if (!book || !book->TeachesSpell()) continue;
                auto* spell = book->GetSpell();
                if (spell && NameOf(spell) == name && (plugin.empty() || IEquals(ToRef(spell).plugin, plugin))) return spell;
            }
        }
        return FindByName<RE::SpellItem>(name, plugin);
    }
    if (type == "shout") {
        // Dragons have their own shouts with the player's names; prefer the one the player knows,
        // then one whose words carry translations ("Force", "Balance", "Push").
        RE::TESShout* withWords = nullptr;
        if (auto* dh = RE::TESDataHandler::GetSingleton()) {
            for (auto* sh : dh->GetFormArray<RE::TESShout>()) {
                if (!sh || NameOf(sh) != name || (!plugin.empty() && !IEquals(ToRef(sh).plugin, plugin))) continue;
                if (Controller::Get().Game().PlayerKnows(ToRef(sh))) return sh;
                if (!withWords && sh->variations[0].word && sh->variations[0].word->translation.c_str() &&
                    *sh->variations[0].word->translation.c_str()) {
                    withWords = sh;
                }
            }
        }
        return withWords ? withWords : FindByName<RE::TESShout>(name, plugin);
    }
    if (type == "weapon") return FindByName<RE::TESObjectWEAP>(name, plugin);
    if (type == "armor") return FindByName<RE::TESObjectARMO>(name, plugin);
    if (type == "ammo") return FindByName<RE::TESAmmo>(name, plugin);
    if (type == "potion" || type == "poison" || type == "food") return FindByName<RE::AlchemyItem>(name, plugin);
    if (type == "scroll") return FindByName<RE::ScrollItem>(name, plugin);
    if (type == "light") return FindByName<RE::TESObjectLIGH>(name, plugin);
    if (type == "npc") return FindByName<RE::TESNPC>(name, plugin);
    if (type == "book") return FindByName<RE::TESObjectBOOK>(name, plugin);
    if (type == "effect") return FindByName<RE::EffectSetting>(name, plugin);
    return nullptr;
}

// What the console's setplayerteammate does for us. Test mode calls the engine instead of the
// console: console compiles from an SKSE task (a job thread) crashed in Engine Fixes' allocator.
void MakeTeammate(RE::Actor* actor)
{
    auto* p = Player();
    if (!actor || !p || actor->IsPlayerTeammate()) return;
    actor->GetActorRuntimeData().boolBits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
    ++p->GetInfoRuntimeData().teammateCount;
}

RE::ActorValue AvByName(const std::string& n)
{
    static const std::map<std::string, RE::ActorValue> m = {
        { "Health", RE::ActorValue::kHealth }, { "Magicka", RE::ActorValue::kMagicka }, { "Stamina", RE::ActorValue::kStamina },
        { "Alteration", RE::ActorValue::kAlteration }, { "Conjuration", RE::ActorValue::kConjuration },
        { "Destruction", RE::ActorValue::kDestruction }, { "Illusion", RE::ActorValue::kIllusion },
        { "Restoration", RE::ActorValue::kRestoration }, { "ShoutRecoveryMult", RE::ActorValue::kShoutRecoveryMult },
    };
    auto it = m.find(n);
    return it == m.end() ? RE::ActorValue::kNone : it->second;
}

float SkillXp(RE::ActorValue av)
{
    auto* p = Player();
    if (!p) return 0.0f;
    auto* skills = p->GetPlayerRuntimeData().skills;
    if (!skills || !skills->data) return 0.0f;
    const int idx = static_cast<int>(av) - static_cast<int>(RE::ActorValue::kOneHanded);
    if (idx < 0 || idx >= static_cast<int>(RE::PlayerCharacter::PlayerSkills::Data::Skill::kTotal)) return 0.0f;
    return skills->data->skills[idx].xp;
}

RE::Actor* Follower()
{
    auto& game = Controller::Get().Game();
    for (const auto& f : game.GetFollowers(10000.0f)) {
        RE::NiPointer<RE::Actor> a;
        if (RE::LookupReferenceByHandle(static_cast<RE::RefHandle>(f.handle), a) && a) return a.get();
    }
    return nullptr;
}

std::string OpenMenus()
{
    std::string out;
    auto* ui = RE::UI::GetSingleton();
    if (!ui) return out;
    for (auto& [name, entry] : ui->menuMap) {
        if (name.c_str() && ui->IsMenuOpen(name.c_str())) {
            if (!out.empty()) out += ", ";
            out += name.c_str();
        }
    }
    return out;
}

struct StepRecord {
    std::size_t index = 0;
    std::string kind;
    std::string detail;
    bool ok = true;
    std::string message;
};

struct ScriptRecord {
    std::string name;
    std::vector<StepRecord> steps;
    int passed = 0;
    int failed = 0;
    double seconds = 0.0;
};

struct Snapshot {
    float magicka = 0.0f;
    float followerHealth = 0.0f;
    std::map<RE::FormID, int> counts;
    std::map<RE::ActorValue, float> xp;
    RE::NiPoint3 position;
};

}  // namespace

struct TestMode::Impl {
    enum class Phase { WaitMenu, MenuDelay, Coc, WaitPlayer, Grant, Settle, Running, Done };

    json run;
    json fixture;
    std::vector<std::filesystem::path> scripts;
    std::vector<ScriptRecord> results;
    Phase phase = Phase::WaitMenu;
    double phaseAt = 0.0;
    bool loadedSignal = false;
    std::size_t script = 0;
    json steps;
    std::size_t step = 0;
    double stepAt = 0.0;
    double waitUntil = 0.0;
    bool stepStarted = false;
    std::optional<ExecResult> lastResult;
    struct SayPending {
        std::mutex mutex;
        std::optional<ExecResult> result;
    };
    std::shared_ptr<SayPending> sayPending;  // a "say" step waiting for the player update
    std::optional<Command> lastCommand;
    std::map<std::string, Snapshot> snapshots;
    double started = 0.0;
    std::vector<RE::FormID> casts;  // spells the player cast, newest last
    std::string info;               // measurements from the last expect, added to its record
    bool loadIssued = false;
    bool loadSettling = false;
    double loadSettleAt = 0.0;

    void Go(Phase p)
    {
        phase = p;
        phaseAt = SteadySeconds();
    }
    [[nodiscard]] double InPhase() const { return SteadySeconds() - phaseAt; }

    void Record(const json& s, bool ok, std::string message)
    {
        auto& r = results.back();
        StepRecord rec;
        rec.index = step;
        rec.kind = s.is_object() && !s.empty() ? s.begin().key() : "?";
        rec.detail = s.dump();
        if (rec.detail.size() > 200) rec.detail.resize(200);
        rec.ok = ok;
        rec.message = std::move(message);
        (ok ? r.passed : r.failed) += 1;
        logs::info("test {} step {} [{}]: {} {}", r.name, step, rec.kind, ok ? "PASS" : "FAIL", rec.message);
        r.steps.push_back(std::move(rec));
    }

    void WriteReport()
    {
        int passed = 0, failed = 0;
        json scriptsJ = json::array();
        for (const auto& r : results) {
            passed += r.passed;
            failed += r.failed;
            json st = json::array();
            for (const auto& s : r.steps) {
                st.push_back({ { "index", s.index }, { "kind", s.kind }, { "detail", s.detail }, { "ok", s.ok }, { "message", s.message } });
            }
            scriptsJ.push_back({ { "name", r.name }, { "passed", r.passed }, { "failed", r.failed }, { "seconds", r.seconds }, { "steps", st } });
        }
        auto& c = Controller::Get();
        const auto ver = REL::Module::get().version();
        json report{
            { "passed", passed },
            { "failed", failed },
            { "runtime", ver.string() },
            { "listener", c.Listener().StatusText() },
            { "listenerRestarts", c.Listener().Restarts() },
            { "seconds", SteadySeconds() - started },
            { "scripts", scriptsJ },
            { "recognitionLog", c.Log().Export() },
        };
        const auto path = run.value("report", (c.GetPaths().skseLogDir / "TinvaakTestReport.json").string());
        persist::WriteFileAtomic(std::filesystem::path(path), report.dump(2));
        logs::info("test report written: {} passed, {} failed -> {}", passed, failed, path);
    }

    void Quit()
    {
        if (!run.value("quit", true)) return;
        if (auto* main = RE::Main::GetSingleton()) {
            main->GetRuntimeData().quitGame = true;
        }
    }

    // ---------------------------------------------------------------- fixture

    // What reloading a fixture save used to undo. There is no fixture save: a save started from
    // an SKSE task runs on a job thread, and in a new game with the Creation Club content (whose
    // start-up scripts add to leveled lists) it crashed writing those lists, in every run after
    // the first few. Plugin data, effects, hands, cooldowns and actor values are reset instead.
    void ResetBetweenScripts()
    {
        auto& c = Controller::Get();
        auto& game = c.Game();
        if (game.IsConcentrating()) game.StopConcentration();
        c.OnRevert();      // recitals, outfits and the undo ledger, as a reload would
        c.OnGameLoaded();  // cancels input sequences, rebuilds the vocabulary
        for (const auto& s : fixture.value("spells", json::array())) {
            const auto spec = s.get<std::string>();
            if (auto* form = Resolve(spec.find(':') == std::string::npos ? "spell:" + spec : spec)) game.DispelAllFrom(ToRef(form));
        }
        game.ClearHands();
        if (auto* p = Player()) {
            p->DrawWeaponMagicHands(false);
            auto* proc = p->GetActorRuntimeData().currentProcess;
            if (proc && proc->high) proc->high->voiceRecoveryTime = 0.0f;
        }
        Grant(false);  // actor values, words of power, the follower
        logs::info("TEST MODE: reset for the next script");
    }

    void Grant(bool full)
    {
        auto* p = Player();
        if (!p) return;
        auto* owner = p->AsActorValueOwner();
        if (owner) {
            const float magicka = fixture.value("magicka", 400.0f);
            const float health = fixture.value("health", 300.0f);
            owner->SetBaseActorValue(RE::ActorValue::kMagicka, magicka);
            owner->SetBaseActorValue(RE::ActorValue::kHealth, health);
            owner->RestoreActorValue(RE::ActorValue::kMagicka, 10000.0f);
            owner->RestoreActorValue(RE::ActorValue::kHealth, 10000.0f);
        }
        // Words of power do not live on the player; mark them learned and unlocked each time.
        for (const auto& name : fixture.value("shouts", json::array())) {
            const auto spec = name.get<std::string>();
            auto* form = Resolve(spec.find('|') != std::string::npos ? spec : "shout:" + spec);
            auto* shout = form ? form->As<RE::TESShout>() : nullptr;
            if (!shout) {
                logs::warn("fixture: shout {} not found", name.dump());
                continue;
            }
            if (full) {
                const auto* before = BaseSpellList(p);
                const bool added = p->AddShout(shout);
                const auto* list = BaseSpellList(p);
                const bool has = list && list->shouts &&
                                 std::find(list->shouts, list->shouts + list->numShouts, shout) != list->shouts + list->numShouts;
                logs::info("fixture: AddShout({}) returned {}; base list {} before, {} shouts after, has it: {}", NameOf(shout), added,
                           before ? "present" : "absent", list ? list->numShouts : 0u, has);
            }
            for (auto& v : shout->variations) {
                if (v.word) {
                    v.word->formFlags |= (RE::TESForm::RecordFlags::kKnown | RE::TESForm::RecordFlags::kUnlocked);
                    v.word->AddChange(1);
                    // The engine's own unlock as well. Not the console's TeachWord/UnlockWord:
                    // a dozen console compiles in a row from an SKSE task crashed in Engine
                    // Fixes' allocator.
                    if (full) p->UnlockWord(v.word);
                }
            }
        }
        if (full) {
            DumpNames(Controller::Get().GetPaths().skseLogDir / "TinvaakFormNames.json");
            for (const auto& s : fixture.value("spells", json::array())) {
                const auto spec = s.get<std::string>();
                auto* form = Resolve(spec.find(':') == std::string::npos ? "spell:" + spec : spec);
                if (auto* spell = form ? form->As<RE::SpellItem>() : nullptr) {
                    p->AddSpell(spell);
                } else {
                    logs::warn("fixture: spell {} not found", spec);
                }
            }
            for (const auto& item : fixture.value("items", json::array())) {
                const auto spec = item.value("item", std::string{});
                auto* obj = Resolve(spec);
                auto* bound = obj ? obj->As<RE::TESBoundObject>() : nullptr;
                if (!bound) {
                    logs::warn("fixture: item {} not found", spec);
                    continue;
                }
                const int count = item.value("count", 1);
                if (item.contains("temper")) {
                    auto* xl = new RE::ExtraDataList();
                    xl->Add(new RE::ExtraHealth(item["temper"].get<float>()));
                    p->AddObjectToContainer(bound, xl, count, nullptr);
                } else {
                    p->AddObjectToContainer(bound, nullptr, count, nullptr);
                }
            }
            if (auto refKey = fixture.value("followerRef", std::string{}); !refKey.empty()) {
                // Bring the existing reference over (placing a second copy of a unique NPC crashed).
                auto* ref = Resolve(refKey);
                auto* follower = ref ? ref->As<RE::TESObjectREFR>() : nullptr;
                if (follower) {
                    follower->Enable(false);
                    MakeTeammate(follower->As<RE::Actor>());
                    // Moved from an SKSE task it crashed in Actor::MoveToHigh; move it on the
                    // next player update, once it is enabled.
                    RunOnPlayerUpdate([handle = follower->GetHandle()] {
                        auto ref = handle.get();
                        auto* player = Player();
                        if (ref && player) ref->MoveTo(player);
                    });
                } else {
                    logs::warn("fixture: follower ref {} not found", refKey);
                }
            } else if (auto npcName = fixture.value("follower", std::string{}); !npcName.empty()) {
                if (auto* npc = Resolve("npc:" + npcName); npc && npc->As<RE::TESNPC>()) {
                    auto placed = p->PlaceObjectAtMe(npc->As<RE::TESBoundObject>(), true);
                    if (placed) MakeTeammate(placed->As<RE::Actor>());
                } else {
                    logs::warn("fixture: follower {} not found", npcName);
                }
            }
        } else if (auto* f = Follower()) {
            MakeTeammate(f);
        }
    }

    // ---------------------------------------------------------------- steps

    std::optional<std::string> CheckExpect(const json& e)
    {
        auto& c = Controller::Get();
        auto& game = c.Game();
        auto* p = Player();
        if (!p) return "no player";
        auto handCheck = [&](const char* key, bool left) -> std::optional<std::string> {
            if (!e.contains(key)) return std::nullopt;
            const auto want = e[key].get<std::string>();
            auto* now = p->GetEquippedObject(left);
            if (want == "none") {
                return now ? std::optional<std::string>(std::format("{} hand holds {}", key, NameOf(now))) : std::nullopt;
            }
            auto* form = Resolve(want);
            if (!form) return "cannot resolve " + want;
            if (now != form) return std::format("{} hand holds {}, wanted {}", key, now ? NameOf(now) : "nothing", NameOf(form));
            return std::nullopt;
        };
        if (auto r = handCheck("right", false)) return r;
        if (auto r = handCheck("left", true)) return r;
        if (e.contains("voice")) {
            auto* form = Resolve(e["voice"].get<std::string>());
            auto* now = p->GetActorRuntimeData().selectedPower;
            if (now != form) return std::format("voice slot holds {}, wanted {}", now ? NameOf(now) : "nothing", NameOf(form));
        }
        auto activeCount = [&](const std::string& spec, bool onFollower) -> std::optional<int> {
            auto* form = Resolve(spec);
            if (!form) return std::nullopt;
            RE::Actor* who = onFollower ? Follower() : p;
            if (!who) return std::nullopt;
            return static_cast<int>(game.GetEffectsOn(who, ToRef(form)).size());
        };
        if (e.contains("active")) {
            const bool onFollower = e.value("on", std::string("player")) == "follower";
            auto n = activeCount(e["active"].get<std::string>(), onFollower);
            if (!n) return "cannot resolve " + e["active"].get<std::string>() + (onFollower ? " or no follower" : "");
            const int want = e.value("count", -1);
            if (want >= 0 ? *n != want : *n < 1) return std::format("{} active {} time(s), wanted {}", e["active"].get<std::string>(), *n, want >= 0 ? std::to_string(want) : ">= 1");
        }
        if (e.contains("notActive")) {
            auto n = activeCount(e["notActive"].get<std::string>(), false);
            if (!n) return "cannot resolve " + e["notActive"].get<std::string>();
            if (*n != 0) {
                // Each instance as the game holds it, to tell a missed dispel from a revived effect.
                std::string list;
                auto* form = Resolve(e["notActive"].get<std::string>());
                if (auto* target = p ? p->AsMagicTarget() : nullptr; target && form) {
                    target->VisitActiveEffects([&](RE::ActiveEffect* ae) {
                        if (ae && ae->spell == form) {
                            list += std::format(" [id {} elapsed {:.1f}/{:.0f} flags {:08X}]", ae->usUniqueID, ae->elapsedSeconds, ae->duration,
                                                static_cast<std::uint32_t>(ae->flags.underlying()));
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                }
                return std::format("{} still active ({}){}", e["notActive"].get<std::string>(), *n, list);
            }
        }
        const auto status = game.GetStatus();
        if (e.contains("magicka")) {
            const auto& m = e["magicka"];
            if (m.contains("lt") && !(status.magicka < m["lt"].get<float>())) return std::format("magicka {:.1f} not < {}", status.magicka, m["lt"].dump());
            if (m.contains("gt") && !(status.magicka > m["gt"].get<float>())) return std::format("magicka {:.1f} not > {}", status.magicka, m["gt"].dump());
        }
        if (e.contains("magickaSpent")) {
            const auto& m = e["magickaSpent"];
            const auto it = snapshots.find(m.value("since", std::string{}));
            if (it == snapshots.end()) return "no snapshot " + m.value("since", std::string{});
            const float spent = it->second.magicka - status.magicka;
            info += std::format("magicka spent {:.1f}; ", spent);
            if (m.contains("approx")) {
                const float want = m["approx"].get<float>();
                const float tol = m.value("tol", std::max(2.0f, want * 0.1f));
                if (std::abs(spent - want) > tol) return std::format("spent {:.1f} magicka, wanted {:.1f} +- {:.1f}", spent, want, tol);
            }
            if (m.contains("gt") && !(spent > m["gt"].get<float>())) return std::format("spent {:.1f} magicka, not > {}", spent, m["gt"].dump());
            if (m.contains("lt") && !(spent < m["lt"].get<float>())) return std::format("spent {:.1f} magicka, not < {}", spent, m["lt"].dump());
        }
        if (e.contains("xpGained")) {
            const auto& m = e["xpGained"];
            const auto it = snapshots.find(m.value("since", std::string{}));
            if (it == snapshots.end()) return "no snapshot";
            const auto av = AvByName(m.value("skill", std::string{}));
            const float gained = SkillXp(av) - it->second.xp[av];
            info += std::format("{} XP {:.2f}; ", m.value("skill", std::string{}), gained);
            if (m.contains("gt") && !(gained > m["gt"].get<float>())) return std::format("gained {:.2f} {} XP, not > {}", gained, m.value("skill", std::string{}), m["gt"].dump());
            if (m.contains("approx")) {
                const float want = m["approx"].get<float>();
                const float tol = m.value("tol", std::max(0.5f, want * 0.15f));
                if (std::abs(gained - want) > tol) return std::format("gained {:.2f} XP, wanted {:.2f} +- {:.2f}", gained, want, tol);
            }
            if (m.contains("store")) snapshots["xp:" + m["store"].get<std::string>()].magicka = gained;
            if (m.contains("matches")) {
                const float other = snapshots["xp:" + m["matches"].get<std::string>()].magicka;
                const float tol = m.value("tol", std::max(0.5f, other * 0.2f));
                if (std::abs(gained - other) > tol) return std::format("gained {:.2f} XP, hand cast gave {:.2f}", gained, other);
            }
        }
        if (e.contains("count")) {
            const auto& m = e["count"];
            auto* form = Resolve(m.value("item", std::string{}));
            if (!form) return "cannot resolve " + m.value("item", std::string{});
            const int n = game.ItemCount(ToRef(form));
            if (m.contains("eq") && n != m["eq"].get<int>()) return std::format("{} x{}, wanted {}", NameOf(form), n, m["eq"].get<int>());
        }
        if (e.contains("countDelta")) {
            const auto& m = e["countDelta"];
            auto* form = Resolve(m.value("item", std::string{}));
            const auto it = snapshots.find(m.value("since", std::string{}));
            if (!form || it == snapshots.end()) return "cannot resolve item or snapshot";
            const int before = it->second.counts.contains(form->GetFormID()) ? it->second.counts.at(form->GetFormID()) : 0;
            const int delta = game.ItemCount(ToRef(form)) - before;
            if (delta != m.value("eq", 0)) return std::format("{} changed by {}, wanted {}", NameOf(form), delta, m.value("eq", 0));
        }
        for (const char* key : { "rightName", "leftName" }) {
            if (!e.contains(key)) continue;
            auto* now = p->GetEquippedObject(std::string_view(key) == "leftName");
            const auto want = e[key].get<std::string>();
            if (NameOf(now) != want) return std::format("{} is '{}', wanted '{}'", key, NameOf(now), want);
        }
        if (e.contains("shoutCooldown")) {
            const auto& m = e["shoutCooldown"];
            if (m.contains("gt") && !(status.shoutCooldown > m["gt"].get<float>())) return std::format("shout cooldown {:.1f}, not > {}", status.shoutCooldown, m["gt"].dump());
            if (m.contains("lt") && !(status.shoutCooldown < m["lt"].get<float>())) return std::format("shout cooldown {:.1f}, not < {}", status.shoutCooldown, m["lt"].dump());
        }
        if (e.contains("listener")) {
            const bool ready = c.Listener().GetState() == Supervisor::State::Ready;
            if ((e["listener"] == "ready") != ready) return "listener: " + c.Listener().StatusText();
        }
        if (e.contains("hudHidden") && e["hudHidden"].get<bool>() != c.HudHidden()) {
            return std::format("HUD hidden {}, wanted {}", c.HudHidden(), e["hudHidden"].get<bool>());
        }
        if (e.contains("listening") && e["listening"].get<bool>() != c.ListeningActive()) {
            return std::format("listening is {}", c.ListeningActive() ? "on" : "off");
        }
        auto wornCheck = [&](const char* key, bool want) -> std::optional<std::string> {
            if (!e.contains(key)) return std::nullopt;
            auto* form = Resolve(e[key].get<std::string>());
            if (!form) return "cannot resolve " + e[key].get<std::string>();
            const auto ref = ToRef(form);
            const auto worn = game.GetWorn();
            const bool is = std::ranges::any_of(worn, [&](const OutfitPiece& w) { return w.form == ref; });
            if (is != want) {
                std::string why;
                if (form->Is(RE::FormType::Ammo)) {
                    // What the game reports, to tell a failed equip from a failed read.
                    auto* cur = p->GetCurrentAmmo();
                    why = std::format(" (current ammo: {} {}; wanted {}", cur ? NameOf(cur) : std::string("none"), cur ? ToRef(cur).Key() : std::string(), ref.Key());
                    auto inv = p->GetInventory([&](RE::TESBoundObject& o) { return &o == form; });
                    for (auto& [obj, data] : inv) {
                        why += std::format("; carried {}", data.first);
                        if (data.second && data.second->extraLists) {
                            for (auto* xl : *data.second->extraLists) {
                                if (!xl) continue;
                                why += std::format(", list count {} worn {} wornLeft {}", xl->GetCount(), xl->HasType(RE::ExtraDataType::kWorn),
                                                   xl->HasType(RE::ExtraDataType::kWornLeft));
                            }
                        } else {
                            why += ", no extra lists";
                        }
                    }
                    why += ")";
                }
                return std::format("{} {}{}", NameOf(form), want ? "not worn" : "still worn", why);
            }
            return std::nullopt;
        };
        if (auto r = wornCheck("worn", true)) return r;
        if (auto r = wornCheck("notWorn", false)) return r;
        if (e.contains("wornFingerprint")) {
            const auto& m = e["wornFingerprint"];
            auto* form = Resolve(m.value("item", std::string{}));
            if (!form) return "cannot resolve item";
            const auto ref = ToRef(form);
            const auto want = m.value("contains", std::string{});
            for (const auto& w : game.GetWorn()) {
                if (w.form == ref) {
                    if (w.fingerprint.find(want) == std::string::npos) return std::format("worn copy is '{}', wanted '{}'", w.fingerprint, want);
                    return std::nullopt;
                }
            }
            return NameOf(form) + " not worn";
        }
        if (e.contains("poisoned")) {
            const bool left = e["poisoned"] == "left";
            auto* weapon = p->GetEquippedObject(left);
            if (!weapon) return "no weapon";
            bool poisoned = false;
            auto inv = p->GetInventory([&](RE::TESBoundObject& o) { return &o == weapon; });
            for (auto& [obj, data] : inv) {
                if (!data.second || !data.second->extraLists) continue;
                for (auto* xl : *data.second->extraLists) {
                    if (xl && xl->HasType(RE::ExtraDataType::kPoison)) poisoned = true;
                }
            }
            if (!poisoned) return "weapon not poisoned";
        }
        if (e.contains("recitalRunning")) {
            const bool running = c.Exec().Runner().Running();
            if (running != e["recitalRunning"].get<bool>()) return std::format("recital running = {}", running);
        }
        if (e.contains("recitals") && static_cast<int>(c.Data().recitals.size()) != e["recitals"].get<int>()) {
            return std::format("{} recitals saved", c.Data().recitals.size());
        }
        if (e.contains("outfits") && static_cast<int>(c.Data().outfits.size()) != e["outfits"].get<int>()) {
            return std::format("{} outfits saved", c.Data().outfits.size());
        }
        if (e.contains("known")) {
            auto* form = Resolve(e["known"].get<std::string>());
            if (!form || !game.PlayerKnows(ToRef(form))) return e["known"].get<std::string>() + " not known";
        }
        if (e.contains("shoutCast")) {
            const auto& m = e["shoutCast"];
            auto* form = Resolve(m.value("shout", std::string{}));
            auto* shout = form ? form->As<RE::TESShout>() : nullptr;
            const int words = m.value("words", 1);
            if (!shout || words < 1 || words > 3 || !shout->variations[words - 1].spell) return "cannot resolve shout";
            const auto want = shout->variations[words - 1].spell->GetFormID();
            if (std::ranges::find(casts, want) == casts.end()) {
                std::string seen;
                for (auto id : casts) seen += std::format("{:08X} ", id);
                return std::format("no {}-word cast of {} (casts: {})", words, NameOf(shout), seen);
            }
        }
        if (e.contains("shoutCooldownFor")) {
            // The voice cooldown a shout of N words starts: that variation's recovery time times
            // the player's shout recovery multiplier, minus what has run down since.
            const auto& m = e["shoutCooldownFor"];
            auto* form = Resolve(m.value("shout", std::string{}));
            auto* shout = form ? form->As<RE::TESShout>() : nullptr;
            const int words = m.value("words", 1);
            if (!shout || words < 1 || words > 3 || !p || !p->AsActorValueOwner()) return "cannot resolve shout";
            const float want = shout->variations[words - 1].recoveryTime * p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kShoutRecoveryMult);
            const float have = p->GetVoiceRecoveryTime();
            info += std::format("cooldown {:.2f}, {}-word recovery {:.2f}; ", have, words, want);
            // The shout sequence settles for a second or two after the release; recovery times
            // of one shout's word counts differ by 5 s or more.
            if (!(have > want - 4.0f && have <= want + 0.01f)) return std::format("cooldown {:.2f}, wanted about {:.2f}", have, want);
        }
        if (e.contains("moved")) {
            const auto& m = e["moved"];
            const auto it = snapshots.find(m.value("since", std::string{}));
            if (it == snapshots.end() || !p) return "no snapshot";
            const float d = p->GetPosition().GetDistance(it->second.position);
            info += std::format("moved {:.0f}; ", d);
            if (!(d > m.value("gt", 0.0f))) return std::format("moved {:.0f}, not > {}", d, m["gt"].dump());
        }
        if (e.contains("followerHealed")) {
            const auto& m = e["followerHealed"];
            const auto it = snapshots.find(m.value("since", std::string{}));
            auto* f = Follower();
            if (it == snapshots.end() || !f || !f->AsActorValueOwner()) return "no snapshot or follower";
            const float gained = f->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth) - it->second.followerHealth;
            if (!(gained > m.value("gt", 0.0f))) return std::format("follower health changed by {:.1f}", gained);
        }
        if (e.contains("hud")) {
            const auto line = c.Hud().line;
            if (line.find(e["hud"].get<std::string>()) == std::string::npos) return "HUD shows '" + line + "'";
        }
        if (e.contains("lastResult")) {
            if (!lastResult) return "no result yet";
            if ((e["lastResult"] == "ok") != lastResult->ok) return "last result: " + lastResult->hud;
        }
        if (e.contains("vocabulary")) {
            auto snap = c.Vocab();
            const auto key = e["vocabulary"].get<std::string>();
            bool found = false;
            if (snap) {
                for (const auto& entry : snap->vocab->Entries()) {
                    if (entry.display == key) found = true;
                }
            }
            if (!found) return "vocabulary has no " + key;
        }
        return std::nullopt;
    }

    void TakeSnapshot(const std::string& name)
    {
        Snapshot s;
        s.magicka = Controller::Get().Game().GetStatus().magicka;
        if (auto* f = Follower(); f && f->AsActorValueOwner()) s.followerHealth = f->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
        if (auto* p = Player()) {
            for (auto& [obj, n] : p->GetInventoryCounts()) s.counts[obj->GetFormID()] = n;
            s.position = p->GetPosition();
        }
        for (auto av : { RE::ActorValue::kAlteration, RE::ActorValue::kConjuration, RE::ActorValue::kDestruction,
                         RE::ActorValue::kIllusion, RE::ActorValue::kRestoration }) {
            s.xp[av] = SkillXp(av);
        }
        snapshots[name] = s;
    }

    // Returns true when the step is finished.
    bool RunStep(const json& s)
    {
        auto& c = Controller::Get();
        auto& game = c.Game();
        const double now = SteadySeconds();
        if (!stepStarted) {
            stepStarted = true;
            stepAt = now;
            waitUntil = 0.0;
        }
        const double inStep = now - stepAt;
        if (inStep > s.value("timeout", kStepTimeoutSec)) {
            Record(s, false, "timed out; open menus: " + OpenMenus());
            loadIssued = false;
            sayPending.reset();
            return true;
        }
        if (s.contains("say")) {
            // Runs on the player update like a spoken command; the result arrives a frame later.
            if (!sayPending) {
                sayPending = std::make_shared<SayPending>();
                c.InjectText(s["say"].get<std::string>(), "test", [pending = sayPending](ExecResult result) {
                    std::lock_guard lock(pending->mutex);
                    pending->result = std::move(result);
                });
                return false;
            }
            std::optional<ExecResult> got;
            {
                std::lock_guard lock(sayPending->mutex);
                got = sayPending->result;
            }
            if (!got) return false;
            sayPending.reset();
            const auto r = *got;
            lastResult = r;
            const auto want = s.value("result", std::string("ok"));
            bool ok = want == "any" || (want == "ok" && r.ok) || (want == "fail" && !r.ok && !r.hud.starts_with("rejected")) ||
                      (want == "rejected" && r.hud.starts_with("rejected"));
            std::string msg = r.hud;
            if (ok && s.contains("hud") && r.hud.find(s["hud"].get<std::string>()) == std::string::npos) {
                ok = false;
                msg = "HUD '" + r.hud + "' lacks '" + s["hud"].get<std::string>() + "'";
            }
            Record(s, ok, msg);
            return true;
        }
        if (s.contains("teach")) {
            // Starts a Teach on the named entry (not a shout's words); the next clips are its takes.
            const auto name = s["teach"].get<std::string>();
            auto snap = c.Vocab();
            std::string key;
            if (snap) {
                for (const auto& e : snap->vocab->Entries()) {
                    if (e.display == name && e.kind != EntryKind::Dovahzul) {
                        key = e.key;
                        break;
                    }
                }
            }
            if (key.empty()) {
                Record(s, false, "vocabulary has no " + name);
                return true;
            }
            c.StartTeach(key);
            Record(s, c.Teaching(), c.Teaching() ? "teaching " + name : "Teach did not start");
            return true;
        }
        if (s.contains("teachShout")) {
            const auto name = s["teachShout"].get<std::string>();
            std::string key;
            if (auto snap = c.Vocab()) {
                for (const auto& e : snap->vocab->Entries()) {
                    if (e.display == name && e.kind == EntryKind::Shout) {
                        key = e.key;
                        break;
                    }
                }
            }
            if (key.empty()) {
                Record(s, false, "vocabulary has no shout " + name);
                return true;
            }
            c.StartShoutTeach(key);
            const auto hud = c.Hud().line;
            const auto want = s.value("hudHas", std::string{});
            Record(s, c.Teaching() && hud.find(want) != std::string::npos, "HUD: " + hud);
            return true;
        }
        if (s.contains("cancelTeach")) {
            c.CancelTeach();
            Record(s, !c.Teaching(), c.Teaching() ? "still teaching" : "cancelled");
            return true;
        }
        if (s.contains("waitTeach")) {
            if (!c.Teaching()) {
                Record(s, true, std::format("done; HUD: {}", c.Hud().line));
                return true;
            }
            if (inStep > s["waitTeach"].get<double>()) {
                Record(s, false, "still teaching");
                return true;
            }
            return false;
        }
        if (s.contains("clip")) {
            if (inStep == 0.0 || waitUntil == 0.0) {
                lastCommand.reset();
                const auto root = std::filesystem::path(run.value("clipRoot", std::string{}));
                const auto path = root / s["clip"].get<std::string>();
                if (!c.Listener().Send(ipc::InjectClip{ path.string() })) {
                    Record(s, false, "listener not ready: " + c.Listener().StatusText());
                    return true;
                }
                waitUntil = now + s.value("within", 10.0);
                return false;
            }
            if (lastCommand) {
                const auto want = s.value("expectKind", std::string{});
                const bool ok = want.empty() || ToString(lastCommand->kind) == want;
                Record(s, ok, std::format("heard {} -> {}", lastCommand->Describe(), lastResult ? lastResult->hud : ""));
                return true;
            }
            if (now > waitUntil) {
                const bool expectNothing = s.value("expectKind", std::string{}) == "none";
                Record(s, expectNothing, expectNothing ? "nothing triggered" : "no command recognised");
                return true;
            }
            return false;
        }
        if (s.contains("wait")) {
            if (waitUntil == 0.0) waitUntil = now + s["wait"].get<double>();
            return now >= waitUntil;
        }
        if (s.contains("waitIdle")) {
            const bool idle = !game.IsBusy() && !c.Exec().Runner().Running();
            if (idle && inStep > 0.3) return true;
            if (inStep > s["waitIdle"].get<double>()) {
                const auto st = game.GetStatus();
                Record(s, false, std::format("still busy: runner state {}, adapter busy {}, staggered {}, menu {} [{}], paused {}, magicka {:.0f}, clock {:.1f}",
                                             static_cast<int>(c.Exec().Runner().GetState()), game.IsBusy(), st.staggered,
                                             st.inBlockingMenu, OpenMenus(), RE::UI::GetSingleton()->GameIsPaused(), st.magicka, game.Now()));
                return true;
            }
            return false;
        }
        if (s.contains("waitListener")) {
            if (c.Listener().GetState() == Supervisor::State::Ready && inStep > 0.5) {
                Record(s, true, c.Listener().StatusText());
                return true;
            }
            if (inStep > s["waitListener"].get<double>()) {
                Record(s, false, c.Listener().StatusText());
                return true;
            }
            return false;
        }
        if (s.contains("expect")) {
            info.clear();
            const auto err = CheckExpect(s["expect"]);
            // Effects and equips can take a frame or two: retry for up to "within" seconds.
            if (err && inStep < s.value("within", 1.5)) return false;
            Record(s, !err.has_value(), err.value_or(s.value("label", std::string("ok"))) + (info.empty() ? "" : " (" + info + ")"));
            return true;
        }
        if (s.contains("snapshot")) {
            TakeSnapshot(s["snapshot"].get<std::string>());
            return true;
        }
        if (s.contains("press")) {
            // Press and release a bound key ("ptt" or "mute"), as the input sink would.
            const auto which = s["press"].get<std::string>();
            const Binding b = which == "mute" ? c.GetSettings().mute : c.GetSettings().pushToTalk;
            if (!b.Bound()) {
                Record(s, false, which + " is not bound");
                return true;
            }
            c.OnBinding(b, true);
            c.OnBinding(b, false);
            return true;
        }
        if (s.contains("setting")) {
            json j = c.GetSettings();
            j.merge_patch(s["setting"]);
            c.GetSettings() = j.get<Settings>();
            c.MarkVocabularyDirty();
            return true;
        }
        if (s.contains("console")) {
            Console(s["console"].get<std::string>(), Player());
            return true;
        }
        if (s.contains("weapons")) {
            if (auto* p = Player()) p->DrawWeaponMagicHands(s["weapons"] == "drawn");
            if (waitUntil == 0.0) waitUntil = now + 1.5;
            return now >= waitUntil;
        }
        if (s.contains("equip")) {
            for (auto& [hand, spec] : s["equip"].items()) {
                auto* form = Resolve(spec.get<std::string>());
                if (!form) continue;
                if (hand == "voice") game.EquipVoice(ToRef(form));
                else if (form->Is(RE::FormType::Spell)) game.EquipSpell(ToRef(form), hand == "left" ? Hand::Left : Hand::Right);
                else game.EquipItem(ToRef(form), hand == "left" ? Hand::Left : Hand::Right, {});
            }
            return true;
        }
        if (s.contains("addItem")) {
            if (auto* obj = Resolve(s["addItem"].get<std::string>()); obj && obj->As<RE::TESBoundObject>() && Player()) {
                Player()->AddObjectToContainer(obj->As<RE::TESBoundObject>(), nullptr, s.value("count", 1), nullptr);
            }
            return true;
        }
        if (s.contains("setAV")) {
            const auto& m = s["setAV"];
            const auto av = AvByName(m.value("av", std::string{}));
            if (auto* owner = Player() ? Player()->AsActorValueOwner() : nullptr) {
                const float cur = owner->GetActorValue(av);
                const float want = m.value("value", cur);
                if (m.value("base", false)) owner->SetBaseActorValue(av, want);  // multipliers, rates
                else if (want < cur) owner->DamageActorValue(av, cur - want);
                else owner->RestoreActorValue(av, want - cur);
            }
            return true;
        }
        if (s.contains("damageFollower")) {
            if (auto* f = Follower(); f && f->AsActorValueOwner()) f->AsActorValueOwner()->DamageActorValue(RE::ActorValue::kHealth, s["damageFollower"].get<float>());
            else Record(s, false, "no follower");
            return true;
        }
        if (s.contains("clearCasts")) {
            casts.clear();
            return true;
        }
        if (s.contains("clearCooldown")) {
            auto* proc = Player() ? Player()->GetActorRuntimeData().currentProcess : nullptr;
            if (proc && proc->high) proc->high->voiceRecoveryTime = 0.0f;
            return true;
        }
        if (s.contains("dispelAll")) {
            if (auto* form = Resolve(s["dispelAll"].get<std::string>())) game.DispelAllFrom(ToRef(form));
            return true;
        }
        if (s.contains("killListener")) {
            c.Listener().KillListenerForTest();
            return true;
        }
        if (s.contains("saveGame")) {
            if (waitUntil == 0.0) {
                // From an SKSE task the save crashed writing leveled lists; save on a player update.
                RunOnPlayerUpdate([name = s["saveGame"].get<std::string>()] {
                    if (auto* mgr = RE::BGSSaveLoadManager::GetSingleton()) mgr->Save(name.c_str());
                });
                waitUntil = now + 3.0;
            }
            if (now < waitUntil) return false;
            Record(s, true, "save requested; open menus: " + OpenMenus());
            return true;
        }
        if (s.contains("loadGame")) {
            if (!loadIssued) {
                loadIssued = true;
                loadSettling = false;
                loadedSignal = false;
                if (auto* mgr = RE::BGSSaveLoadManager::GetSingleton()) mgr->Load(std::string(s["loadGame"].get<std::string>()).c_str());
                return false;
            }
            if (!loadSettling && loadedSignal && Player() && Player()->Is3DLoaded()) {
                loadSettling = true;
                loadSettleAt = now;
            }
            if (loadSettling && now - loadSettleAt > kSettleSec) {
                loadIssued = false;
                Grant(false);
                Record(s, true, "loaded");
                return true;
            }
            return false;
        }
        if (s.contains("note")) {
            return true;
        }
        Record(s, false, "unknown step");
        return true;
    }
};

TestMode& TestMode::Get()
{
    static TestMode t;
    if (!t.impl_) {
        t.impl_ = std::make_unique<Impl>();
        const auto file = Controller::Get().GetPaths().userDir / "testrun.json";
        std::string err;
        if (auto j = persist::ReadJsonFile(file, &err)) {
            t.impl_->run = *j;
            for (const auto& s : j->value("scripts", json::array())) t.impl_->scripts.emplace_back(s.get<std::string>());
            if (auto fx = persist::ReadJsonFile(j->value("fixture", std::string{}))) t.impl_->fixture = *fx;
            logs::info("TEST MODE: {} scripts", t.impl_->scripts.size());
        } else {
            t.impl_->phase = Impl::Phase::Done;
            t.impl_->scripts.clear();
        }
    }
    return t;
}

TestMode::~TestMode() = default;

bool TestMode::Active() const noexcept { return impl_ && !impl_->scripts.empty() && impl_->phase != Impl::Phase::Done; }

void TestMode::Console(const std::string& command, RE::TESObjectREFR* target)
{
    auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
    auto* script = factory ? factory->Create() : nullptr;
    if (!script) {
        logs::warn("console: no script factory");
        return;
    }
    script->SetCommand(command);
    script->CompileAndRun(target);
    delete script;
    logs::info("console: {}", command);
}

void TestMode::OnMainMenu()
{
    if (!Active()) return;
    if (impl_->phase == Impl::Phase::WaitMenu) {
        impl_->started = SteadySeconds();
        impl_->Go(Impl::Phase::MenuDelay);
    }
}

void TestMode::OnGameLoaded()
{
    if (impl_) impl_->loadedSignal = true;
}

void TestMode::OnCommandResult(const Command& command, const ExecResult& result)
{
    if (!Active()) return;
    impl_->lastCommand = command;
    impl_->lastResult = result;
}

void TestMode::OnSpellCast(RE::FormID spell)
{
    if (!Active()) return;
    impl_->casts.push_back(spell);
    if (impl_->casts.size() > 64) impl_->casts.erase(impl_->casts.begin());
}

void TestMode::Tick()
{
    if (!Active()) return;
    auto& m = *impl_;
    // A fresh test character gets tutorial pop-ups that pause the game; close them.
    if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen("Tutorial Menu")) {
        if (auto* q = RE::UIMessageQueue::GetSingleton()) q->AddMessage("Tutorial Menu", RE::UI_MESSAGE_TYPE::kHide, nullptr);
    }
    auto* p = Player();
    using P = Impl::Phase;
    if (m.phase != P::WaitMenu && m.phase != P::Running && m.InPhase() > kPhaseTimeoutSec) {
        logs::error("TEST MODE: stuck in phase {}", static_cast<int>(m.phase));
        if (m.results.empty()) m.results.push_back({ "setup" });
        m.Record(json{ { "phase", static_cast<int>(m.phase) } }, false, "setup timed out");
        m.WriteReport();
        m.Go(P::Done);
        m.Quit();
        return;
    }
    switch (m.phase) {
    case P::WaitMenu: break;
    case P::MenuDelay:
        if (m.InPhase() < 4.0) break;
        // Every run starts a new game and grants the kit; scripts share that session and are
        // reset in between (see ResetBetweenScripts for why there is no fixture save).
        Console("coc " + m.fixture.value("cell", std::string("QASmoke")));
        m.Go(P::WaitPlayer);
        break;
    case P::WaitPlayer:
        if (p && p->Is3DLoaded() && p->GetParentCell() && m.InPhase() > 2.0) {
            Controller::Get().OnGameLoaded();
            m.Go(P::Grant);
        }
        break;
    case P::Grant:
        if (m.InPhase() < kSettleSec) break;
        m.Grant(true);
        m.Go(P::Settle);
        break;
    case P::Settle:
        if (m.InPhase() < kSettleSec) break;
        if (m.script >= m.scripts.size()) {
            m.WriteReport();
            m.Go(P::Done);
            m.Quit();
            break;
        }
        {
            ScriptRecord rec;
            rec.name = m.scripts[m.script].stem().string();
            m.results.push_back(rec);
            auto j = persist::ReadJsonFile(m.scripts[m.script]);
            m.steps = j ? j->value("steps", json::array()) : json::array();
            if (!j) m.Record(json{ { "load", m.scripts[m.script].string() } }, false, "cannot read script");
            m.step = 0;
            m.stepStarted = false;
            m.sayPending.reset();
            m.snapshots.clear();
            m.lastResult.reset();
            logs::info("TEST MODE: running {}", rec.name);
            // What the player can say right now, for debugging failed matches.
            if (auto snap = Controller::Get().Vocab()) {
                json v = json::array();
                for (const auto& e : snap->vocab->Entries()) {
                    v.push_back({ { "kind", ToString(e.kind) }, { "display", e.display }, { "key", e.key }, { "spoken", e.spoken } });
                }
                persist::WriteFileAtomic(Controller::Get().GetPaths().skseLogDir / "TinvaakVocabulary.json", v.dump(1));
            }
            // Shout words as the game sees them.
            for (const auto& name : m.fixture.value("shouts", json::array())) {
                const auto spec = name.get<std::string>();
                auto* form = Resolve(spec.find('|') != std::string::npos ? spec : "shout:" + spec);
                auto* shout = form ? form->As<RE::TESShout>() : nullptr;
                if (!shout) continue;
                for (int i = 0; i < 3; ++i) {
                    auto* w = shout->variations[i].word;
                    const std::uint32_t flags = w ? w->GetFormFlags() : 0u;
                    logs::info("shout {} word {}: '{}' ({}) flags {:08X}", NameOf(shout), i + 1, w ? NameOf(w) : std::string("(none)"),
                               w ? Vocabulary::DecodeDragonScript(NameOf(w)) : std::string(), flags);
                }
            }
        }
        m.Go(P::Running);
        break;
    case P::Running: {
        if (m.step >= m.steps.size()) {
            m.results.back().seconds = m.InPhase();
            ++m.script;
            m.WriteReport();  // partial report after each script
            if (m.script >= m.scripts.size()) {
                m.Go(P::Done);
                m.Quit();
                break;
            }
            m.ResetBetweenScripts();
            m.Go(P::Settle);
            break;
        }
        try {
            if (m.RunStep(m.steps[m.step])) {
                ++m.step;
                m.stepStarted = false;
                m.sayPending.reset();
            m.sayPending.reset();
            }
        } catch (const std::exception& e) {
            m.Record(m.steps[m.step], false, std::string("exception: ") + e.what());
            ++m.step;
            m.stepStarted = false;
            m.sayPending.reset();
        }
        break;
    }
    case P::Done: break;
    }
}

}  // namespace tvk::plugin
