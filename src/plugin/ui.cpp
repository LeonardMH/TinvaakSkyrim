// SPDX-License-Identifier: MIT
// Menu pages under the "Tinvaak" section of SKSE Menu Framework. Every page edits the same
// UI-independent Settings and CharacterData the rest of the plugin uses.
#include "pch.h"

#include <fstream>

#include "plugin/menu_framework.h"

#include "core/model/keys.h"
#include "core/outfit/wear.h"
#include "core/recital/recorder.h"
#include "core/text/normalize.h"
#include "plugin/controller.h"
#include "plugin/hud.h"
#include "plugin/ui.h"
#include "plugin/util.h"

namespace tvk::plugin::Ui {

namespace I = ImGuiMCP;

namespace {

std::map<std::string, std::string> g_strings;

void LoadStrings()
{
    const auto file = Controller::Get().GetPaths().pluginHome / "lang" / "en.json";
    if (auto j = persist::ReadJsonFile(file); j && j->is_object()) {
        for (auto it = j->begin(); it != j->end(); ++it) {
            if (it->is_string()) g_strings[it.key()] = it->get<std::string>();
        }
    }
}

// Edits a std::string through ImGui's char buffer.
bool InputString(const char* label, std::string& value, std::size_t cap = 256)
{
    std::vector<char> buf(cap, '\0');
    std::memcpy(buf.data(), value.data(), std::min(value.size(), cap - 1));
    if (I::InputText(label, buf.data(), buf.size(), I::ImGuiInputTextFlags_EnterReturnsTrue)) {
        value = buf.data();
        return true;
    }
    return false;
}

std::string JoinList(const std::vector<std::string>& v)
{
    std::string out;
    for (const auto& s : v) {
        if (!out.empty()) out += ", ";
        out += s;
    }
    return out;
}

std::vector<std::string> SplitList(const std::string& s)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s + ",") {
        if (c == ',') {
            while (!cur.empty() && cur.front() == ' ') cur.erase(cur.begin());
            while (!cur.empty() && cur.back() == ' ') cur.pop_back();
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    return out;
}

template <class E, std::size_t N>
bool EnumCombo(const char* label, E& value, const std::array<const char*, N>& names)
{
    int v = static_cast<int>(value);
    if (I::Combo(label, &v, names.data(), static_cast<int>(N))) {
        value = static_cast<E>(v);
        return true;
    }
    return false;
}

std::string BindingText(const Binding& b)
{
    if (!b.Bound()) return T("Unbound");
    return KeyName(b);
}

void Help(const char* text)
{
    if (I::IsItemHovered()) I::SetTooltip("%s", text);
}

// "Push-to-talk key: N  [Bind] [Clear]". While binding, the next key pressed is taken (through
// the framework's input callback, see OnMenuInput); Esc cancels, Delete or Backspace clears.
bool BindingRow(Controller& c, const char* label, const char* id, Binding& b)
{
    bool changed = false;
    I::PushID(id);
    I::Text("%s: %s", label, BindingText(b).c_str());
    I::SameLine();
    const bool capturing = c.CaptureTarget() == &b;
    if (I::Button(capturing ? T("Press a key (Esc cancels)") : T("Bind"))) {
        if (capturing) c.CancelCaptureBinding();
        else c.BeginCaptureBinding(&b);
    }
    I::SameLine();
    if (I::Button(T("Clear"))) {
        if (capturing) c.CancelCaptureBinding();
        b = {};
        changed = true;
    }
    I::PopID();
    return changed;
}

bool __stdcall OnMenuInput(RE::InputEvent* event)
{
    if (!event || event->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) return false;
    const auto* button = event->AsButtonEvent();
    if (!button) return false;
    return Controller::Get().CaptureBindingInput(event->GetDevice(), button->GetIDCode(), button->IsDown());
}

void __stdcall OnMenuEvent(SKSEMenuFramework::Model::EventType type)
{
    if (type == SKSEMenuFramework::Model::kCloseMenu) {
        auto& c = Controller::Get();
        c.CancelCaptureBinding();
        c.FlushSettings();
    }
}

// A slider with a box beside it for typing an exact value. Returns true if the value changed.
bool SliderWithBox(const char* label, float* v, float min, float max, const char* format, const char* help = nullptr)
{
    bool changed = false;
    I::PushID(label);
    const float box = I::GetFontSize() * 5.0f;
    const float slider = std::max(box, I::GetContentRegionAvail().x - box - I::GetFontSize() * 9.0f);
    I::SetNextItemWidth(slider);
    changed |= I::SliderFloat("##slider", v, min, max, format, I::ImGuiSliderFlags_AlwaysClamp);
    if (help) Help(help);
    I::SameLine();
    I::SetNextItemWidth(box);
    if (I::InputFloat("##value", v, 0.0f, 0.0f, format)) {
        *v = std::clamp(*v, min, max);
        changed = true;
    }
    I::SameLine();
    I::Text("%s", label);
    I::PopID();
    return changed;
}

// Show, alignment, position and size of one HUD element. Returns true if anything changed.
bool HudElementControls(const char* name, const char* id, HudElement& e)
{
    bool changed = false;
    I::PushID(id);
    changed |= I::Checkbox(name, &e.show);
    if (e.show) {
        I::Indent();
        int align = static_cast<int>(e.align);
        I::Text("%s:", T("Alignment"));
        I::SameLine();
        changed |= I::RadioButton(T("Left"), &align, static_cast<int>(HudAlign::Left));
        I::SameLine();
        changed |= I::RadioButton(T("Center"), &align, static_cast<int>(HudAlign::Center));
        I::SameLine();
        changed |= I::RadioButton(T("Right"), &align, static_cast<int>(HudAlign::Right));
        e.align = static_cast<HudAlign>(align);
        changed |= SliderWithBox(T("Position X"), &e.x, 0.0f, 1.0f, "%.3f",
                                 T("The point the text lines up on (its left edge, center or right edge, per Alignment): 0 is the left of the screen, 1 the right."));
        changed |= SliderWithBox(T("Position Y"), &e.y, 0.0f, 0.98f, "%.3f",
                                 T("Where its top sits: 0 is the top of the screen, 1 the bottom."));
        changed |= SliderWithBox(T("Size"), &e.scale, 0.5f, 3.0f, "%.3f");
        I::Unindent();
    }
    I::PopID();
    return changed;
}

// ---------------------------------------------------------------- General

void __stdcall General()
{
    auto& c = Controller::Get();
    auto& s = c.GetSettings();
    bool changed = false;
    c.RequestLevelMeter();

    I::SeparatorText(T("Listener"));
    I::Text("%s: %s", T("Status"), c.Listener().StatusText().c_str());
    I::SameLine();
    if (I::Button(T("Restart listener"))) c.RestartListener();
    I::Text("%s: %s", T("Model"), s.modelId.c_str());
    if (I::Checkbox(T("Enable voice"), &s.voiceEnabled)) {
        changed = true;
        if (s.voiceEnabled) c.RestartListener();
    }
    I::ProgressBar(std::clamp(c.MicLevel() * 8.0f, 0.0f, 1.0f), I::ImVec2{ -1.0f, 0.0f },
                   c.SpeechActive() ? T("speech") : T("microphone level"));
    if (const auto mic = c.MicProblem(); !mic.empty()) {
        I::TextColored(I::ImVec4{ 0.95f, 0.45f, 0.40f, 1.0f }, "%s %s", T("The microphone is"), mic.c_str());
        I::TextWrapped("%s", T("Tinvaak hears only silence. Unmute it with the headset's mute button, or in Windows Settings > System > Sound > Input."));
    }
    if (I::BeginCombo(T("Microphone"), s.micDevice.empty() ? T("System default") : s.micDevice.c_str())) {
        if (c.Devices().empty()) c.RequestDevices();
        if (I::Selectable(T("System default"), s.micDevice.empty())) {
            s.micDevice.clear();
            c.Listener().Send(ipc::SetDevice{ "" });
            changed = true;
        }
        for (const auto& d : c.Devices()) {
            if (I::Selectable(d.c_str(), d == s.micDevice)) {
                s.micDevice = d;
                c.Listener().Send(ipc::SetDevice{ d });
                changed = true;
            }
        }
        I::EndCombo();
    }

    I::SeparatorText(T("Listening"));
    int mode = static_cast<int>(s.mode);
    if (I::RadioButton(T("Open mic"), &mode, 0)) changed = true;
    I::SameLine();
    if (I::RadioButton(T("Push-to-talk"), &mode, 1)) changed = true;
    s.mode = static_cast<ListenMode>(mode);
    changed |= BindingRow(c, T("Push-to-talk key"), "ptt", s.pushToTalk);
    if (s.mode == ListenMode::PushToTalk) {
        I::Indent();
        int style = s.pushToTalkToggle ? 1 : 0;
        if (I::RadioButton(T("Hold to talk"), &style, 0)) changed = true;
        I::SameLine();
        if (I::RadioButton(T("Press to toggle"), &style, 1)) changed = true;
        s.pushToTalkToggle = style == 1;
        Help(T("Toggle: press the key to start listening, press it again to stop. While on, it listens like open mic."));
        I::Unindent();
    }
    changed |= BindingRow(c, T("Mute key"), "mute", s.mute);
    changed |= I::SliderFloat(T("Sensitivity"), &s.vadSensitivity, 0.0f, 1.0f, "%.2f");
    Help(T("Higher hears quieter speech, and more background noise."));
    changed |= I::SliderFloat(T("Acceptance threshold"), &s.acceptThreshold, 0.5f, 0.95f, "%.2f");
    Help(T("How sure Tinvaak must be before it acts. Raise it if it fires on chatter."));
    changed |= I::SliderFloat(T("Margin"), &s.margin, 0.0f, 0.2f, "%.2f");
    I::Text("%s: \"%s\" / \"%s\"", T("Pause and resume"), JoinList(s.words.Forms(Word::Pause)).c_str(),
            JoinList(s.words.Forms(Word::Resume)).c_str());

    I::SeparatorText(T("Casting"));
    changed |= EnumCombo(T("Bare spell names"), s.equipStyle, std::array<const char*, 3>{ "Vanilla (right, then left)", "Always right", "Always left" });
    changed |= EnumCombo(T("Cast command mode"), s.singleCastMode, std::array<const char*, 2>{ "Native (animation)", "Quick (instant)" });
    changed |= EnumCombo(T("Recital cast mode"), s.recitalCastMode, std::array<const char*, 2>{ "Native (animation)", "Quick (instant)" });
    changed |= EnumCombo(T("Drink by effect"), s.potionPolicy, std::array<const char*, 3>{ "Strongest", "Weakest", "Smallest that covers" });

    I::SeparatorText(T("HUD"));
    Hud::Preview();
    I::TextWrapped("%s", T("While this page is open, both show on screen (the result line with a sample) so you can place them."));
    changed |= HudElementControls(T("Listening indicator"), "indicator", s.hud.indicator);
    changed |= HudElementControls(T("Result line"), "line", s.hud.line);
    if (s.hud.line.show) {
        I::Indent();
        changed |= SliderWithBox(T("Stays for (seconds)"), &s.hud.fadeSec, 0.5f, 10.0f, "%.2f");
        I::Unindent();
    }
    if (I::Button(T("Reset HUD layout"))) {
        s.hud = HudSettings{};
        changed = true;
    }
    if (changed) c.SettingsChanged();
}

// ---------------------------------------------------------------- Vocabulary

std::string g_vocabFilter;
std::map<std::string, std::string> g_aliasEdit;

void __stdcall VocabularyPage()
{
    auto& c = Controller::Get();
    auto snap = c.Vocab();
    if (!snap) {
        I::TextWrapped("%s", T("Load a game to see what you can say."));
        return;
    }
    const auto& v = *snap->vocab;
    I::Text("%zu %s, %zu %s", v.Entries().size(), T("entries"), v.BiasPhrases().size(), T("spoken forms"));
    if (I::Checkbox(T("Shouts by the English meaning of their words"), &c.GetSettings().shoutEnglishWords)) c.SettingsChanged();
    Help(T("\"Force\", \"force balance\", \"force balance push\" for Fus Ro Dah, as the game writes under each word. Left out where another name says the same."));
    if (c.Teaching()) {
        I::TextColored(I::ImVec4{ 0.45f, 0.8f, 0.55f, 1.0f }, "%s", T("Teaching: say what the screen shows (the menu can stay open)."));
        I::SameLine();
        if (I::Button(T("Cancel teach"))) c.CancelTeach();
    } else {
        I::TextDisabled("%s", T("Teach: say a name a few times; how the recognizer writes it becomes another way to say it."));
    }
    if (!v.Clashes().empty() && I::CollapsingHeader(std::format("{} ({})###clashes", T("Name clashes"), v.Clashes().size()).c_str())) {
        for (const auto& clash : v.Clashes()) {
            std::string who;
            for (auto i : clash.entries) who += std::format("{} {}; ", ToString(v.Entries()[i].kind), v.Entries()[i].display);
            I::BulletText("\"%s\": %s", clash.spoken.c_str(), who.c_str());
        }
        I::TextDisabled("%s", T("Order: recital, outfit, spell or shout, power, item. Say a verb (cast, equip, drink, wear) to choose."));
    }
    InputString(T("Filter"), g_vocabFilter);
    const auto filter = text::Normalize(g_vocabFilter);
    if (I::BeginTable("vocab", 5, I::ImGuiTableFlags_Borders | I::ImGuiTableFlags_RowBg | I::ImGuiTableFlags_ScrollY | I::ImGuiTableFlags_Resizable,
                      I::ImVec2{ 0.0f, 420.0f })) {
        I::TableSetupColumn(T("Name"));
        I::TableSetupColumn(T("Kind"));
        I::TableSetupColumn(T("Spoken forms"));
        I::TableSetupColumn(T("Add alias"));
        I::TableSetupColumn(T("Listen"));
        I::TableHeadersRow();
        for (const auto& e : v.Entries()) {
            if (!filter.empty() && text::Normalize(e.display).find(filter) == std::string::npos) continue;
            I::TableNextRow();
            I::PushID(e.key.c_str());
            I::TableSetColumnIndex(0);
            I::Text("%s", e.display.c_str());
            I::TableSetColumnIndex(1);
            I::Text("%s", ToString(e.kind).data());
            I::TableSetColumnIndex(2);
            I::TextWrapped("%s", JoinList(e.spoken).c_str());
            I::TableSetColumnIndex(3);
            auto& edit = g_aliasEdit[e.key];
            I::SetNextItemWidth(-60.0f);
            if (InputString("##alias", edit) && !edit.empty()) {
                c.Aliases()[e.key].push_back(text::Normalize(edit));
                edit.clear();
                c.SaveAliases();
                c.MarkVocabularyDirty();
            }
            I::SameLine();
            if (e.kind == EntryKind::Shout) {
                if (I::Button(T("Teach shout"))) c.StartShoutTeach(e.key);
                Help(T("Walks through each word count of this shout, three takes each."));
            } else if (I::Button(T("Teach"))) {
                c.StartTeach(e.key);
            }
            I::TableSetColumnIndex(4);
            bool listen = true;
            if (I::Checkbox("##listen", &listen) && !listen) {
                c.GetSettings().excluded.insert(e.key);
                c.SettingsChanged();
            }
            I::PopID();
        }
        I::EndTable();
    }
    auto& excluded = c.GetSettings().excluded;
    if (!excluded.empty() && I::CollapsingHeader(T("Excluded"))) {
        for (auto it = excluded.begin(); it != excluded.end();) {
            I::PushID(it->c_str());
            I::Text("%s", it->c_str());
            I::SameLine();
            const bool restore = I::Button(T("Listen again"));
            I::PopID();
            if (restore) {
                it = excluded.erase(it);
                c.SettingsChanged();
            } else {
                ++it;
            }
        }
    }
    if (!c.Aliases().empty() && I::CollapsingHeader(T("Aliases"))) {
        for (auto& [key, list] : c.Aliases()) {
            I::PushID(key.c_str());
            I::Text("%s: %s", key.c_str(), JoinList(list).c_str());
            I::SameLine();
            if (I::Button(T("Clear"))) {
                list.clear();
                c.SaveAliases();
                c.MarkVocabularyDirty();
            }
            I::PopID();
        }
    }
}

// ---------------------------------------------------------------- Command words

std::map<int, std::string> g_wordEdit;

void __stdcall CommandWordsPage()
{
    auto& c = Controller::Get();
    auto& words = c.GetSettings().words;
    I::TextWrapped("%s", T("Each command word can have several spoken forms, separated by commas. Press Enter to apply."));
    for (std::size_t i = 0; i < kWordCount; ++i) {
        const auto w = static_cast<Word>(i);
        auto& edit = g_wordEdit[static_cast<int>(i)];
        if (edit.empty()) edit = JoinList(words.Forms(w));
        I::PushID(static_cast<int>(i));
        if (InputString(std::string(WordKey(w)).c_str(), edit)) {
            words.SetForms(w, SplitList(edit));
            edit = JoinList(words.Forms(w));
            c.SettingsChanged();
        }
        I::SameLine();
        if (I::Button(T("Default"))) {
            words.SetForms(w, {});
            edit = JoinList(words.Forms(w));
            c.SettingsChanged();
        }
        I::PopID();
    }
}

// ---------------------------------------------------------------- Recitals

std::string g_libraryNote;
int g_addSpell = 0;

void StepEditor(Recital& r, CharacterData& data, bool& changed)
{
    auto& c = Controller::Get();
    if (I::BeginTable("steps", 5, I::ImGuiTableFlags_Borders | I::ImGuiTableFlags_RowBg)) {
        I::TableSetupColumn(T("Step"));
        I::TableSetupColumn(T("Skip if active (s)"));
        I::TableSetupColumn(T("Undo"));
        I::TableSetupColumn(T("Order"));
        I::TableSetupColumn("");
        I::TableHeadersRow();
        int moveUp = -1, moveDown = -1, remove = -1;
        for (std::size_t i = 0; i < r.steps.size(); ++i) {
            auto& st = r.steps[i];
            I::TableNextRow();
            I::PushID(static_cast<int>(i));
            I::TableSetColumnIndex(0);
            const bool missing = st.kind != StepKind::Outfit && !Lookup(st.form);
            I::Text("%s %s%s", ToString(st.kind).data(), st.name.empty() ? st.form.Key().c_str() : st.name.c_str(), missing ? " (missing)" : "");
            I::TableSetColumnIndex(1);
            if (st.kind != StepKind::Outfit) {
                I::SetNextItemWidth(90.0f);
                changed |= I::InputFloat("##skip", &st.skipIfActiveSec, 5.0f, 30.0f, "%.0f");
            }
            I::TableSetColumnIndex(2);
            I::SetNextItemWidth(130.0f);
            changed |= EnumCombo("##undo", st.undo, std::array<const char*, 5>{ "dispel", "recast", "removeSpell", "restoreOutfit", "none" });
            Help(T("A transformation fully reverts only if its own script cleans up when the effect ends."));
            I::TableSetColumnIndex(3);
            if (I::Button(T("Up"))) moveUp = static_cast<int>(i);
            I::SameLine();
            if (I::Button(T("Down"))) moveDown = static_cast<int>(i);
            I::TableSetColumnIndex(4);
            if (I::Button(T("Remove"))) remove = static_cast<int>(i);
            I::PopID();
        }
        I::EndTable();
        if (moveUp > 0) std::swap(r.steps[moveUp], r.steps[moveUp - 1]), changed = true;
        if (moveDown >= 0 && moveDown + 1 < static_cast<int>(r.steps.size())) std::swap(r.steps[moveDown], r.steps[moveDown + 1]), changed = true;
        if (remove >= 0) r.steps.erase(r.steps.begin() + remove), changed = true;
    }
    // Add a cast step from a known spell, or an outfit step.
    auto snap = c.Vocab();
    if (snap) {
        std::vector<const VocabEntry*> spells;
        for (const auto& e : snap->vocab->Entries()) {
            if (e.kind == EntryKind::Spell || e.kind == EntryKind::Power) spells.push_back(&e);
        }
        if (!spells.empty()) {
            g_addSpell = std::clamp(g_addSpell, 0, static_cast<int>(spells.size()) - 1);
            I::SetNextItemWidth(260.0f);
            if (I::BeginCombo("##addspell", spells[g_addSpell]->display.c_str())) {
                for (int i = 0; i < static_cast<int>(spells.size()); ++i) {
                    if (I::Selectable(spells[i]->display.c_str(), i == g_addSpell)) g_addSpell = i;
                }
                I::EndCombo();
            }
            I::SameLine();
            if (I::Button(T("Add cast step"))) {
                auto info = c.Game().GetSpell(spells[g_addSpell]->form);
                r.steps.push_back({ StepKind::Cast, spells[g_addSpell]->form, {}, 0.0f,
                                    DefaultUndo(StepKind::Cast, info && info->category == SpellCategory::Ability), spells[g_addSpell]->display });
                changed = true;
            }
        }
    }
    for (const auto& o : data.outfits) {
        I::PushID(o.id.c_str());
        if (I::Button(std::format("{} {}", T("Add outfit step:"), o.name).c_str())) {
            r.steps.push_back({ StepKind::Outfit, {}, o.id, 0.0f, UndoMethod::RestoreOutfit, o.name });
            changed = true;
        }
        I::SameLine();
        I::PopID();
    }
    I::NewLine();
}

void __stdcall RecitalsPage()
{
    auto& c = Controller::Get();
    auto& data = c.Data();
    auto& rec = c.Exec().Recorder();
    if (rec.Active()) {
        I::TextColored(I::ImVec4{ 1.0f, 0.8f, 0.3f, 1.0f }, "%s: %zu", T("Recording"), rec.Count());
    }
    I::TextWrapped("%s", T("Say \"begin recital\", cast and drink what you want, then \"seal recital as <name>\". Or build one here."));
    bool changed = false;
    int removeAt = -1;
    for (std::size_t i = 0; i < data.recitals.size(); ++i) {
        auto& r = data.recitals[i];
        I::PushID(r.id.c_str());
        if (I::CollapsingHeader(std::format("{} ({} {})###{}", r.name, r.steps.size(), T("steps"), r.id).c_str())) {
            if (I::Button(T("Run"))) c.Exec().RunRecital(r);
            I::SameLine();
            if (I::Button(T("End"))) c.ShowHud(c.Exec().EndRecital(r).hud, true);
            I::SameLine();
            if (I::Button(T("Duplicate"))) {
                Recital copy = r;
                std::vector<std::string> ids;
                for (const auto& x : data.recitals) ids.push_back(x.id);
                copy.id = NewId(ids);
                copy.name += " copy";
                data.recitals.push_back(copy);
                changed = true;
                I::PopID();
                break;
            }
            I::SameLine();
            if (I::Button(T("Save to library"))) {
                auto& lib = c.Library().recitals;
                std::erase_if(lib, [&](const Recital& x) { return IEquals(x.name, r.name); });
                lib.push_back(r);
                c.SaveLibrary();
                g_libraryNote = r.name + " saved to the library";
            }
            I::SameLine();
            if (I::Button(T("Delete"))) removeAt = static_cast<int>(i);
            changed |= InputString(T("Name"), r.name);
            std::string aliases = JoinList(r.aliases);
            if (InputString(T("Other names"), aliases)) {
                r.aliases = SplitList(aliases);
                changed = true;
            }
            changed |= EnumCombo(T("Cast mode"), r.castMode, std::array<const char*, 2>{ "Native", "Quick" });
            changed |= EnumCombo(T("Magicka"), r.magickaPolicy, std::array<const char*, 3>{ "Cancel if short", "Cast what fits", "Wait for regen (20 s)" });
            changed |= EnumCombo(T("On stagger or menu"), r.onStagger, std::array<const char*, 2>{ "Pause", "Cancel" });
            changed |= EnumCombo(T("Order"), r.order, std::array<const char*, 2>{ "As recorded", "Shortest buffs last" });
            changed |= I::SliderInt(T("Gap between steps (ms)"), &r.stepGapMs, 0, 2000);
            changed |= I::Checkbox(T("Restore hands afterwards"), &r.afterRun.restoreHands);
            StepEditor(r, data, changed);
        }
        I::PopID();
    }
    if (removeAt >= 0) {
        data.ledger.Erase(data.recitals[removeAt].id);
        data.recitals.erase(data.recitals.begin() + removeAt);
        changed = true;
    }
    if (I::Button(T("New empty recital"))) {
        Recital r;
        std::vector<std::string> ids;
        for (const auto& x : data.recitals) ids.push_back(x.id);
        r.id = NewId(ids);
        r.name = NextRecitalName(data.recitals);
        r.castMode = c.GetSettings().recitalCastMode;
        data.recitals.push_back(r);
        changed = true;
    }

    I::SeparatorText(T("Library (shared by all characters)"));
    if (!g_libraryNote.empty()) I::TextDisabled("%s", g_libraryNote.c_str());
    for (const auto& r : c.Library().recitals) {
        I::PushID(("lib" + r.id).c_str());
        int missing = 0;
        for (const auto& st : r.steps) {
            if (st.kind != StepKind::Outfit && !Lookup(st.form)) ++missing;
        }
        I::Text("%s (%zu %s%s)", r.name.c_str(), r.steps.size(), T("steps"), missing ? std::format(", {} missing", missing).c_str() : "");
        I::SameLine();
        if (I::Button(T("Add from library"))) {
            Recital copy = r;
            std::vector<std::string> ids;
            for (const auto& x : data.recitals) ids.push_back(x.id);
            copy.id = NewId(ids);
            std::erase_if(data.recitals, [&](const Recital& x) { return IEquals(x.name, copy.name); });
            data.recitals.push_back(copy);
            changed = true;
        }
        I::PopID();
    }
    if (changed) c.MarkVocabularyDirty();
}

// ---------------------------------------------------------------- Outfits

std::string g_newOutfit = "New outfit";

void __stdcall OutfitsPage()
{
    auto& c = Controller::Get();
    auto& data = c.Data();
    bool changed = false;
    InputString(T("Name for current outfit"), g_newOutfit);
    I::SameLine();
    if (I::Button(T("Save current outfit"))) {
        Command cmd;
        cmd.kind = CommandKind::SaveOutfit;
        cmd.freeText = text::Normalize(g_newOutfit);
        c.ShowHud(c.Exec().Execute(cmd).hud, true);
        changed = true;
    }
    int removeAt = -1;
    for (std::size_t i = 0; i < data.outfits.size(); ++i) {
        auto& o = data.outfits[i];
        I::PushID(o.id.c_str());
        if (I::CollapsingHeader(std::format("{} ({} {})###{}", o.name, o.pieces.size(), T("pieces"), o.id).c_str())) {
            if (I::Button(T("Wear"))) c.ShowHud(c.Exec().WearOutfit(o).hud, true);
            I::SameLine();
            if (I::Button(T("Save to library"))) {
                auto& lib = c.Library().outfits;
                std::erase_if(lib, [&](const Outfit& x) { return IEquals(x.name, o.name); });
                lib.push_back(o);
                c.SaveLibrary();
            }
            I::SameLine();
            if (I::Button(T("Delete"))) removeAt = static_cast<int>(i);
            changed |= InputString(T("Name"), o.name);
            changed |= I::Checkbox(T("Remove everything else"), &o.removeOthers);
            int removePiece = -1;
            for (std::size_t p = 0; p < o.pieces.size(); ++p) {
                I::PushID(static_cast<int>(p));
                const auto& piece = o.pieces[p];
                I::BulletText("%s (%s)%s", piece.name.empty() ? piece.form.Key().c_str() : piece.name.c_str(), ToString(piece.kind).data(),
                              Lookup(piece.form) ? "" : " missing");
                I::SameLine();
                if (I::Button(T("Remove"))) removePiece = static_cast<int>(p);
                I::PopID();
            }
            if (removePiece >= 0) {
                o.pieces.erase(o.pieces.begin() + removePiece);
                changed = true;
            }
            if (I::Button(T("Add what I wear now"))) {
                for (const auto& w : c.Game().GetWorn()) {
                    if (std::ranges::none_of(o.pieces, [&](const OutfitPiece& x) { return outfit::SamePiece(x, w); })) o.pieces.push_back(w);
                }
                changed = true;
            }
        }
        I::PopID();
    }
    if (removeAt >= 0) {
        data.outfits.erase(data.outfits.begin() + removeAt);
        changed = true;
    }
    I::SeparatorText(T("Library (shared by all characters)"));
    for (const auto& o : c.Library().outfits) {
        I::PushID(("lib" + o.id).c_str());
        I::Text("%s (%zu %s)", o.name.c_str(), o.pieces.size(), T("pieces"));
        I::SameLine();
        if (I::Button(T("Add from library"))) {
            std::erase_if(data.outfits, [&](const Outfit& x) { return IEquals(x.name, o.name); });
            data.outfits.push_back(o);
            changed = true;
        }
        I::PopID();
    }
    if (changed) c.MarkVocabularyDirty();
}

// ---------------------------------------------------------------- Followers

std::map<std::string, std::string> g_nickEdit;

void __stdcall FollowersPage()
{
    auto& c = Controller::Get();
    auto& s = c.GetSettings();
    bool changed = false;
    changed |= I::SliderFloat(T("Range (units)"), &s.followers.range, 500.0f, 10000.0f, "%.0f");
    changed |= I::Checkbox(T("Allow hostile spells on followers"), &s.followers.allowHostile);
    Help(T("Off by default, so a misheard command can't set your follower on fire."));
    I::SeparatorText(T("In range"));
    auto followers = c.Game().GetFollowers(s.followers.range);
    if (followers.empty()) I::TextDisabled("%s", T("No followers in range."));
    for (const auto& f : followers) {
        const auto key = "follower:" + f.base.Key();
        I::PushID(key.c_str());
        I::Text("%s (%.0f)", f.name.c_str(), f.distance);
        auto& edit = g_nickEdit[key];
        if (edit.empty()) edit = JoinList(s.followers.nicknames[key]);
        I::SameLine();
        I::SetNextItemWidth(260.0f);
        if (InputString(T("Nicknames"), edit)) {
            s.followers.nicknames[key] = SplitList(edit);
            changed = true;
        }
        I::PopID();
    }
    if (changed) c.SettingsChanged();
}

// ---------------------------------------------------------------- Balance

std::string g_bookFilter;

void __stdcall BalancePage()
{
    auto& c = Controller::Get();
    auto& s = c.GetSettings();
    bool changed = false;
    changed |= I::SliderFloat(T("Voice cast magicka multiplier"), &s.balance.voiceCostMult, 0.0f, 3.0f, "%.2f");
    changed |= I::SliderFloat(T("Recital magicka multiplier"), &s.balance.recitalCostMult, 0.0f, 3.0f, "%.2f");
    changed |= I::SliderFloat(T("Voice cast cooldown (s)"), &s.balance.cooldownSec, 0.0f, 30.0f, "%.1f");
    changed |= I::Checkbox(T("Skill XP from quick casts"), &s.balance.quickCastXp);
    I::SeparatorText(T("Lore unlock"));
    changed |= I::Checkbox(T("Voice commands need unlocking"), &s.lore.enabled);
    if (s.lore.enabled) {
        changed |= I::Checkbox(T("Unlocked by learning a Word of Power"), &s.lore.wordOfPower);
        I::Text("%s:", T("Or by reading"));
        int remove = -1;
        for (std::size_t i = 0; i < s.lore.books.size(); ++i) {
            I::PushID(static_cast<int>(i));
            I::BulletText("%s", NameOf(Lookup(s.lore.books[i])).c_str());
            I::SameLine();
            if (I::Button(T("Remove"))) remove = static_cast<int>(i);
            I::PopID();
        }
        if (remove >= 0) {
            s.lore.books.erase(s.lore.books.begin() + remove);
            changed = true;
        }
        InputString(T("Find a book"), g_bookFilter);
        const auto filter = text::Normalize(g_bookFilter);
        if (filter.size() >= 3) {
            int shown = 0;
            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                for (auto* book : dh->GetFormArray<RE::TESObjectBOOK>()) {
                    const auto name = NameOf(book);
                    if (name.empty() || text::Normalize(name).find(filter) == std::string::npos) continue;
                    if (++shown > 20) break;
                    I::PushID(static_cast<int>(book->GetFormID()));
                    if (I::Selectable(name.c_str())) {
                        s.lore.books.push_back(ToRef(book));
                        changed = true;
                    }
                    I::PopID();
                }
            }
        }
    }
    if (changed) c.SettingsChanged();
}

// ---------------------------------------------------------------- Maintain

int g_maintainAdd = 0;

void __stdcall MaintainPage()
{
    auto& c = Controller::Get();
    auto& s = c.GetSettings();
    auto& data = c.Data();
    bool changed = false;
    I::TextWrapped("%s", T("Spells kept up: each is cast again shortly before it runs out. Say \"maintain <spell>\" to add one and \"end <spell>\" to stop."));
    changed |= I::Checkbox(T("Maintain spells"), &s.maintain.enabled);
    changed |= I::Checkbox(T("Also in combat"), &s.maintain.inCombat);
    Help(T("Off: spells are recast only out of combat."));
    changed |= I::Checkbox(T("Also while sneaking"), &s.maintain.whileSneaking);
    Help(T("Off: a cast makes noise, so recasts wait until you stand up."));
    changed |= I::SliderFloat(T("Recast with this many seconds left"), &s.maintain.refreshSec, 1.0f, 60.0f, "%.0f");
    changed |= EnumCombo(T("Cast as"), s.maintain.castMode, std::array<const char*, 2>{ "Native (animation, dual casting)", "Quick (instant, one hand)" });
    I::SeparatorText(T("Maintained spells (this character)"));
    if (data.maintained.empty()) I::TextDisabled("%s", T("None yet."));
    int remove = -1;
    for (std::size_t i = 0; i < data.maintained.size(); ++i) {
        auto& m = data.maintained[i];
        I::PushID(static_cast<int>(i));
        I::Text("%s%s", m.name.empty() ? m.spell.Key().c_str() : m.name.c_str(), Lookup(m.spell) ? "" : " (missing)");
        I::SameLine();
        I::SetNextItemWidth(220.0f);
        EnumCombo("##hand", m.hand, std::array<const char*, 3>{ "Left hand", "Right hand", "Both (dual cast when possible)" });
        I::SameLine();
        I::TextDisabled("%s", c.Exec().Maintain().Status(m.spell).c_str());
        I::SameLine();
        if (I::Button(T("Remove"))) remove = static_cast<int>(i);
        I::PopID();
    }
    if (remove >= 0) data.maintained.erase(data.maintained.begin() + remove);
    if (auto snap = c.Vocab()) {
        std::vector<const VocabEntry*> spells;
        for (const auto& e : snap->vocab->Entries()) {
            if (e.kind == EntryKind::Spell && e.concentration != true) spells.push_back(&e);
        }
        if (!spells.empty()) {
            g_maintainAdd = std::clamp(g_maintainAdd, 0, static_cast<int>(spells.size()) - 1);
            I::SetNextItemWidth(260.0f);
            if (I::BeginCombo("##maintainadd", spells[g_maintainAdd]->display.c_str())) {
                for (int i = 0; i < static_cast<int>(spells.size()); ++i) {
                    if (I::Selectable(spells[i]->display.c_str(), i == g_maintainAdd)) g_maintainAdd = i;
                }
                I::EndCombo();
            }
            I::SameLine();
            if (I::Button(T("Maintain"))) {
                Command cmd;
                cmd.kind = CommandKind::MaintainSpell;
                cmd.target = *spells[g_maintainAdd];
                c.ShowHud(c.Exec().Execute(cmd).hud, true);
            }
        }
    }
    if (changed) c.SettingsChanged();
}

// ---------------------------------------------------------------- Log

int g_logFilter = 0;

std::string g_meantFilter;
std::string g_lastLearned;

// "Meant…": pick the name that was said; what was heard becomes another way to say it.
void MeantPicker(Controller& c, const LogEntry& e)
{
    auto snap = c.Vocab();
    if (!snap) {
        I::Text("%s", T("Load a game first."));
        return;
    }
    I::TextWrapped("%s", T("Which name did you say? What was heard becomes another way to say it."));
    InputString(T("Filter"), g_meantFilter);
    const auto filter = text::Normalize(g_meantFilter);
    if (I::BeginChild("names", I::ImVec2{ I::GetFontSize() * 24.0f, I::GetFontSize() * 14.0f })) {
        int shown = 0;
        for (const auto& v : snap->vocab->Entries()) {
            const auto name = v.kind == EntryKind::Dovahzul && !v.extraForms.empty()
                                  ? v.extraForms.front() + " (" + v.display + ")"
                                  : v.display;
            if (!filter.empty() && text::Normalize(name).find(filter) == std::string::npos) continue;
            if (++shown > 80) break;
            if (I::Selectable(std::format("{}  [{}]##{}", name, ToString(v.kind), v.key).c_str())) {
                std::vector<std::string> heard;
                for (const auto& h : e.heard) heard.push_back(h.text);
                g_lastLearned = c.LearnFromHeard(v.key, heard);
                I::CloseCurrentPopup();
            }
        }
    }
    I::EndChild();
}

void __stdcall LogPage()
{
    auto& c = Controller::Get();
    if (!g_lastLearned.empty()) I::TextWrapped("%s", g_lastLearned.c_str());
    I::RadioButton(T("All"), &g_logFilter, 0);
    I::SameLine();
    I::RadioButton(T("Accepted"), &g_logFilter, 1);
    I::SameLine();
    I::RadioButton(T("Rejected"), &g_logFilter, 2);
    I::SameLine();
    if (I::Button(T("Export to file"))) c.ExportLog();
    I::SameLine();
    if (I::Button(T("Clear"))) c.Log().Clear();
    if (I::BeginTable("log", 6, I::ImGuiTableFlags_Borders | I::ImGuiTableFlags_RowBg | I::ImGuiTableFlags_ScrollY | I::ImGuiTableFlags_Resizable,
                      I::ImVec2{ 0.0f, 460.0f })) {
        I::TableSetupColumn(T("Heard"));
        I::TableSetupColumn(T("Command or reason"));
        I::TableSetupColumn(T("Score"));
        I::TableSetupColumn(T("ms"));
        I::TableSetupColumn(T("Result"));
        I::TableSetupColumn("");
        I::TableHeadersRow();
        int row = 0;
        for (const auto& e : c.Log().Snapshot()) {
            if (g_logFilter == 1 && !e.accepted) continue;
            if (g_logFilter == 2 && e.accepted) continue;
            I::TableNextRow();
            I::PushID(row++);
            std::string heard;
            for (const auto& h : e.heard) heard += (heard.empty() ? "" : " | ") + h.text;
            I::TableSetColumnIndex(0);
            I::TextWrapped("%s", heard.c_str());
            I::TableSetColumnIndex(1);
            if (e.accepted) {
                I::Text("%s", e.command.c_str());
            } else {
                I::TextDisabled("%s: %s / %s", e.reason.c_str(), e.command.c_str(), e.runnerUp.c_str());
            }
            I::TableSetColumnIndex(2);
            I::Text("%.2f (%.2f)", e.score, e.margin);
            I::TableSetColumnIndex(3);
            I::Text("%.0f", e.latencyMs);
            I::TableSetColumnIndex(4);
            I::TextWrapped("%s", e.result.c_str());
            I::TableSetColumnIndex(5);
            if (I::Button(T("Copy"))) I::SetClipboardText(RecognitionLog::Format(e).c_str());
            I::SameLine();
            if (I::Button(T("Meant..."))) {
                g_meantFilter.clear();
                I::OpenPopup("meant");
            }
            Help(T("Wrong or missed? Pick what you said, and Tinvaak learns how it heard you."));
            if (I::BeginPopup("meant")) {
                MeantPicker(c, e);
                I::EndPopup();
            }
            I::PopID();
        }
        I::EndTable();
    }
}

}  // namespace

const char* T(const char* english)
{
    auto it = g_strings.find(english);
    return it == g_strings.end() ? english : it->second.c_str();
}

void Register()
{
    LoadStrings();
    if (REL::Module::IsVR()) {
        logs::info("UI: VR; the menu pages are not available (settings stay in settings.json)");
        return;
    }
    if (!SKSEMenuFramework::IsInstalled()) {
        logs::info("UI: SKSE Menu Framework not installed; no menu pages");
        return;
    }
    SKSEMenuFramework::SetSection("Tinvaak");
    // Kept alive for the whole session, as the framework requires.
    static auto* input = SKSEMenuFramework::AddInputEvent(OnMenuInput);
    static auto* events = SKSEMenuFramework::AddEvent(OnMenuEvent, 0.0f);
    (void)input;
    (void)events;
    SKSEMenuFramework::AddSectionItem("General", General);
    SKSEMenuFramework::AddSectionItem("Vocabulary", VocabularyPage);
    SKSEMenuFramework::AddSectionItem("Command words", CommandWordsPage);
    SKSEMenuFramework::AddSectionItem("Recitals", RecitalsPage);
    SKSEMenuFramework::AddSectionItem("Maintain", MaintainPage);
    SKSEMenuFramework::AddSectionItem("Outfits", OutfitsPage);
    SKSEMenuFramework::AddSectionItem("Followers", FollowersPage);
    SKSEMenuFramework::AddSectionItem("Balance", BalancePage);
    SKSEMenuFramework::AddSectionItem("Log", LogPage);
    logs::info("UI: menu pages registered (SKSE Menu Framework {:.1f})", SKSEMenuFramework::GetMenuFrameworkVersion());
}

}  // namespace tvk::plugin::Ui
