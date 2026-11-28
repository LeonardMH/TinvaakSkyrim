// SPDX-License-Identifier: MIT
#include "core/recital/ledger.h"

#include <nlohmann/json.hpp>

namespace tvk {

void UndoLedger::Begin(const std::string& recitalId) { runs_[recitalId] = LedgerRun{ recitalId, {} }; }

void UndoLedger::Add(const std::string& recitalId, LedgerEntry entry)
{
    auto& run = runs_[recitalId];
    run.recitalId = recitalId;
    run.entries.push_back(std::move(entry));
}

const LedgerRun* UndoLedger::Find(const std::string& recitalId) const
{
    auto it = runs_.find(recitalId);
    return it == runs_.end() ? nullptr : &it->second;
}

void UndoLedger::Erase(const std::string& recitalId) { runs_.erase(recitalId); }

// Tokens are only meaningful within a session, so they are not saved; elapsed time is,
// and the plugin re-identifies instances by it after a load.
void to_json(nlohmann::json& j, const EffectInstance& e)
{
    j = nlohmann::json{ { "source", e.source }, { "elapsed", e.elapsed }, { "duration", e.duration } };
}

void from_json(const nlohmann::json& j, EffectInstance& e)
{
    e = EffectInstance{};
    if (j.contains("source")) e.source = j["source"].get<FormRef>();
    e.elapsed = j.value("elapsed", 0.0f);
    e.duration = j.value("duration", 0.0f);
}

void to_json(nlohmann::json& j, const UndoLedger& l)
{
    j = nlohmann::json::array();
    for (const auto& [id, run] : l.runs_) {
        nlohmann::json entries = nlohmann::json::array();
        for (const auto& e : run.entries) {
            entries.push_back({ { "kind", ToString(e.kind) },
                                { "source", e.source },
                                { "undo", ToString(e.undo) },
                                { "instances", e.instances },
                                { "previousWorn", e.previousWorn } });
        }
        j.push_back({ { "recitalId", id }, { "entries", entries } });
    }
}

void from_json(const nlohmann::json& j, UndoLedger& l)
{
    l.runs_.clear();
    if (!j.is_array()) return;
    for (const auto& run : j) {
        LedgerRun r;
        r.recitalId = run.value("recitalId", std::string{});
        if (r.recitalId.empty()) continue;
        for (const auto& e : run.value("entries", nlohmann::json::array())) {
            LedgerEntry le;
            RecitalStep probe;
            from_json(nlohmann::json{ { "kind", e.value("kind", std::string("cast")) }, { "undo", e.value("undo", std::string("dispel")) } }, probe);
            le.kind = probe.kind;
            le.undo = probe.undo;
            if (e.contains("source")) le.source = e["source"].get<FormRef>();
            for (const auto& i : e.value("instances", nlohmann::json::array())) le.instances.push_back(i.get<EffectInstance>());
            for (const auto& p : e.value("previousWorn", nlohmann::json::array())) le.previousWorn.push_back(p.get<OutfitPiece>());
            r.entries.push_back(std::move(le));
        }
        l.runs_[r.recitalId] = std::move(r);
    }
}

}  // namespace tvk
