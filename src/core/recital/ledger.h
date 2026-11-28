// SPDX-License-Identifier: MIT
#pragma once

#include <map>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/exec/game_adapter.h"
#include "core/model/recital.h"

namespace tvk {

// What one recital step applied, so "End <recital>" can undo exactly that.
struct LedgerEntry {
    StepKind kind = StepKind::Cast;
    FormRef source;
    UndoMethod undo = UndoMethod::Dispel;
    std::vector<EffectInstance> instances;     // effects this step created
    std::vector<OutfitPiece> previousWorn;     // outfit steps: what was worn before
};

struct LedgerRun {
    std::string recitalId;
    std::vector<LedgerEntry> entries;
};

class UndoLedger {
public:
    void Begin(const std::string& recitalId);            // a new run replaces the previous one
    void Add(const std::string& recitalId, LedgerEntry entry);
    [[nodiscard]] const LedgerRun* Find(const std::string& recitalId) const;
    void Erase(const std::string& recitalId);
    void Clear() { runs_.clear(); }
    [[nodiscard]] const std::map<std::string, LedgerRun>& Runs() const { return runs_; }
    std::map<std::string, LedgerRun>& MutableRuns() { return runs_; }

    friend void to_json(nlohmann::json& j, const UndoLedger& l);
    friend void from_json(const nlohmann::json& j, UndoLedger& l);

private:
    std::map<std::string, LedgerRun> runs_;
};

void to_json(nlohmann::json& j, const EffectInstance& e);
void from_json(const nlohmann::json& j, EffectInstance& e);

}  // namespace tvk
