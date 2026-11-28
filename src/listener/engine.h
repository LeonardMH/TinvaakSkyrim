// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace tvk::listener {

struct EngineConfig {
    std::filesystem::path modelDir;  // folder holding model.json and the model files
    nlohmann::json model;            // parsed model.json
    int threads = 2;
    float hotwordsScore = 3.5f;
    int maxActivePaths = 4;
};

struct Hypo {
    std::string text;
    float confidence = 0.0f;  // 0..1
    bool biased = false;
};

struct EngineResult {
    std::vector<Hypo> nbest;  // best first
    float audioSec = 0.0f;
    float decodeMs = 0.0f;
};

// A speech recognizer. One engine ships in v1; the interface lets another be added
// without touching the plugin.
class IEngine {
public:
    virtual ~IEngine() = default;
    virtual bool Load(const EngineConfig& config, std::string* error) = 0;
    virtual void SetBias(const std::vector<std::string>& phrases) = 0;  // live vocabulary
    virtual EngineResult Decode(std::span<const float> pcm16k) = 0;
    virtual EngineResult DecodeUnbiased(std::span<const float> pcm16k) = 0;  // Teach
    [[nodiscard]] virtual std::string Name() const = 0;
    [[nodiscard]] virtual bool SupportsBias() const = 0;
};

// Reads <modelDir>/model.json and creates the matching engine (not yet loaded).
[[nodiscard]] std::unique_ptr<IEngine> CreateEngine(const nlohmann::json& model);
[[nodiscard]] bool ReadModelConfig(const std::filesystem::path& modelDir, nlohmann::json& out, std::string* error);

}  // namespace tvk::listener
