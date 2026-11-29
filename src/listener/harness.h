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

// Explains how one phrase matches: the result the plugin would act on, and the best parses.
// For checking a vocabulary.json (the plugin writes one for each character) without the game.
int RunMatch(const std::vector<std::string>& phrases, const std::filesystem::path& vocabulary,
             const std::filesystem::path& aliases);

}  // namespace tvk::listener
