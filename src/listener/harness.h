// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/vocab/vocabulary.h"

namespace tvk::listener {

struct HarnessArgs {
    std::filesystem::path manifest;
    std::filesystem::path modelsDir;
    std::vector<std::string> models;   // model ids under modelsDir
    std::filesystem::path outDir;      // JSON results
    int threads = 2;
    float noiseSnrDb = 0.0f;           // 0: no added noise
    bool useVad = true;                // trim each clip with the VAD like the live pipeline
    float hotwordsScore = 3.5f;
    std::string label;                 // added to the result file name
    std::filesystem::path aliases;     // an aliases.json to apply (taught or learned forms)
};

int RunHarness(const HarnessArgs& args);

// A vocabulary from a manifest's "vocabulary" array (shared with the plugin's test mode).
[[nodiscard]] Vocabulary VocabularyFromJson(const nlohmann::json& entries, const AliasTable& aliases = {});

}  // namespace tvk::listener
