// SPDX-License-Identifier: MIT
#include "core/grammar/command_words.h"

#include <algorithm>

#include <nlohmann/json.hpp>

#include "core/text/normalize.h"

namespace tvk {

namespace {

struct WordInfo {
    std::string_view key;
    std::vector<std::string> defaults;
};

// How the recognizer often writes a default form ("dual" as "do"). These count when matching,
// while that form is in use, but are never sent to the recognizer as hints: a hint "do" would
// pull every utterance toward it.
const std::vector<std::pair<std::string_view, std::vector<std::string>>>& Misheard()
{
    static const std::vector<std::pair<std::string_view, std::vector<std::string>>> table = {
        { "dual", { "duel", "do", "dew", "doo" } },
        { "end", { "in" } },
    };
    return table;
}

const std::array<WordInfo, kWordCount>& Table()
{
    static const std::array<WordInfo, kWordCount> table = { {
        { "left", { "left", "offhand", "off hand" } },
        { "right", { "right", "main hand" } },
        { "both", { "both", "both hands", "dual" } },
        { "cast", { "cast" } },
        { "hold", { "hold", "channel" } },
        { "release", { "release" } },
        { "equip", { "equip", "ready" } },
        { "unequip", { "unequip", "un equip", "remove" } },
        { "drink", { "drink", "quaff" } },
        { "eat", { "eat" } },
        { "apply", { "apply" } },
        { "wear", { "wear", "put on" } },
        { "end", { "end", "dispel" } },
        { "halt", { "halt" } },
        { "clearHands", { "clear hands", "empty hands" } },
        { "beginRecital", { "begin recital" } },
        { "sealRecital", { "seal recital" } },
        { "saveOutfit", { "save outfit" } },
        { "previousOutfit", { "previous outfit" } },
        { "pause", { "tinvaak rest" } },
        { "resume", { "tinvaak listen" } },
        { "on", { "on" } },
        { "as", { "as" } },
        { "torch", { "torch" } },
        { "maintain", { "maintain", "keep up" } },
    } };
    return table;
}

}  // namespace

std::string_view WordKey(Word w) noexcept { return Table()[static_cast<std::size_t>(w)].key; }

std::optional<Word> WordFromKey(std::string_view key) noexcept
{
    const auto& t = Table();
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (t[i].key == key) {
            return static_cast<Word>(i);
        }
    }
    return std::nullopt;
}

CommandWords::CommandWords() { ResetToDefaults(); }

const std::vector<std::string>& CommandWords::Defaults(Word w) { return Table()[static_cast<std::size_t>(w)].defaults; }

void CommandWords::ResetToDefaults()
{
    for (std::size_t i = 0; i < kWordCount; ++i) {
        forms_[i] = Table()[i].defaults;
        UpdateMatchForms(i);
    }
}

void CommandWords::UpdateMatchForms(std::size_t i)
{
    auto& out = matchForms_[i];
    out = forms_[i];
    for (const auto& f : forms_[i]) {
        for (const auto& [form, heard] : Misheard()) {
            if (form != f) continue;
            for (const auto& h : heard) {
                if (std::ranges::find(out, h) == out.end()) out.push_back(h);
            }
        }
    }
}

void CommandWords::SetForms(Word w, const std::vector<std::string>& forms)
{
    std::vector<std::string> clean;
    for (const auto& f : forms) {
        auto n = text::Normalize(f);
        if (!n.empty() && std::ranges::find(clean, n) == clean.end()) {
            clean.push_back(std::move(n));
        }
    }
    forms_[static_cast<std::size_t>(w)] = clean.empty() ? Defaults(w) : clean;
    UpdateMatchForms(static_cast<std::size_t>(w));
}

std::vector<std::string> CommandWords::AllForms() const
{
    std::vector<std::string> out;
    for (const auto& list : forms_) {
        for (const auto& f : list) {
            if (std::ranges::find(out, f) == out.end()) {
                out.push_back(f);
            }
        }
    }
    return out;
}

void to_json(nlohmann::json& j, const CommandWords& w)
{
    j = nlohmann::json::object();
    for (std::size_t i = 0; i < kWordCount; ++i) {
        j[std::string(Table()[i].key)] = w.forms_[i];
    }
}

void from_json(const nlohmann::json& j, CommandWords& w)
{
    w.ResetToDefaults();
    if (!j.is_object()) {
        return;
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        auto word = WordFromKey(it.key());
        if (!word || !it->is_array()) {
            continue;
        }
        std::vector<std::string> forms;
        for (const auto& f : *it) {
            if (f.is_string()) {
                forms.push_back(f.get<std::string>());
            }
        }
        w.SetForms(*word, forms);
    }
}

}  // namespace tvk
