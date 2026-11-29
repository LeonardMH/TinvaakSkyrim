// SPDX-License-Identifier: MIT
// sherpa-onnx engines: an offline transducer biased with per-stream hotwords, and Moonshine.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <mutex>

#include "sherpa-onnx/c-api/c-api.h"

#include "listener/engine.h"
#include "listener/util.h"

namespace tvk::listener {

namespace {

std::string Upper(std::string s)
{
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// Confidence from the recognizer's own token log-probabilities: exp(mean log p).
float Confidence(const SherpaOnnxOfflineRecognizerResult* r)
{
    if (!r || !r->ys_log_probs || r->count <= 0) {
        return 0.8f;
    }
    double sum = 0.0;
    for (int i = 0; i < r->count; ++i) sum += r->ys_log_probs[i];
    return static_cast<float>(std::exp(sum / r->count));
}

class SherpaEngine final : public IEngine {
public:
    explicit SherpaEngine(std::string kind) : kind_(std::move(kind)) {}
    ~SherpaEngine() override
    {
        if (recognizer_) SherpaOnnxDestroyOfflineRecognizer(recognizer_);
    }

    bool Load(const EngineConfig& cfg, std::string* error) override
    {
        const auto& m = cfg.model;
        auto file = [&](const char* key) { return PathUtf8(cfg.modelDir / m.value(key, std::string{})); };
        const std::string tokens = file("tokens");
        std::string encoder, decoder, joiner, merged, bpeVocab, modelType, decoding;

        SherpaOnnxOfflineRecognizerConfig rc{};
        rc.feat_config.sample_rate = 16000;
        rc.feat_config.feature_dim = 80;
        rc.model_config.tokens = tokens.c_str();
        rc.model_config.num_threads = cfg.threads;
        rc.model_config.provider = "cpu";
        rc.model_config.debug = 0;

        if (kind_ == "transducer") {
            encoder = file("encoder");
            decoder = file("decoder");
            joiner = file("joiner");
            rc.model_config.transducer.encoder = encoder.c_str();
            rc.model_config.transducer.decoder = decoder.c_str();
            rc.model_config.transducer.joiner = joiner.c_str();
            // NeMo models (Parakeet) say "modelType": "nemo_transducer"; icefall zipformers leave it out.
            modelType = m.value("modelType", std::string{});
            if (!modelType.empty()) rc.model_config.model_type = modelType.c_str();
            decoding = m.value("decoding", std::string("modified_beam_search"));
            if (m.contains("bpeVocab") && decoding == "modified_beam_search") {
                bpeVocab = file("bpeVocab");
                rc.model_config.modeling_unit = "bpe";
                rc.model_config.bpe_vocab = bpeVocab.c_str();
                supportsBias_ = true;
            }
            rc.decoding_method = decoding.c_str();
            rc.max_active_paths = cfg.maxActivePaths;
            rc.hotwords_score = cfg.hotwordsScore;
            upperHotwords_ = m.value("hotwordsCase", std::string("upper")) == "upper";
        } else if (kind_ == "moonshine") {
            encoder = file("encoder");
            merged = file("mergedDecoder");
            rc.model_config.moonshine.encoder = encoder.c_str();
            rc.model_config.moonshine.merged_decoder = merged.c_str();
            rc.decoding_method = "greedy_search";
        } else {
            if (error) *error = "unknown engine " + kind_;
            return false;
        }
        recognizer_ = SherpaOnnxCreateOfflineRecognizer(&rc);
        if (!recognizer_) {
            if (error) *error = "the recognizer could not load " + PathUtf8(cfg.modelDir);
            return false;
        }
        modelId_ = m.value("id", std::string{});
        return true;
    }

    void SetBias(const std::vector<std::string>& phrases) override
    {
        std::lock_guard lock(mutex_);
        hotwords_.clear();
        for (const auto& p : phrases) {
            if (p.empty()) continue;
            hotwords_ += upperHotwords_ ? Upper(p) : p;
            hotwords_ += '\n';
        }
    }

    EngineResult Decode(std::span<const float> pcm) override { return Run(pcm, true); }
    EngineResult DecodeUnbiased(std::span<const float> pcm) override { return Run(pcm, false); }

    std::string Name() const override { return "sherpa-" + kind_; }
    bool SupportsBias() const override { return supportsBias_; }

private:
    EngineResult Run(std::span<const float> pcm, bool biased)
    {
        EngineResult out;
        out.audioSec = static_cast<float>(pcm.size()) / 16000.0f;
        if (!recognizer_ || pcm.empty()) {
            return out;
        }
        const double t0 = NowMs();
        std::string hotwords;
        {
            std::lock_guard lock(mutex_);
            hotwords = hotwords_;
        }
        const bool useBias = biased && supportsBias_ && !hotwords.empty();
        std::vector<const SherpaOnnxOfflineStream*> streams;
        if (useBias) {
            streams.push_back(SherpaOnnxCreateOfflineStreamWithHotwords(recognizer_, hotwords.c_str()));
        }
        // The unbiased decode is the second hypothesis (or the only one without biasing).
        streams.push_back(SherpaOnnxCreateOfflineStream(recognizer_));
        for (auto* s : streams) {
            SherpaOnnxAcceptWaveformOffline(s, 16000, pcm.data(), static_cast<int32_t>(pcm.size()));
        }
        SherpaOnnxDecodeMultipleOfflineStreams(recognizer_, streams.data(), static_cast<int32_t>(streams.size()));
        for (std::size_t i = 0; i < streams.size(); ++i) {
            const auto* r = SherpaOnnxGetOfflineStreamResult(streams[i]);
            if (r && r->text) {
                Hypo h{ r->text, Confidence(r), useBias && i == 0 };
                const bool dup = std::ranges::any_of(out.nbest, [&](const Hypo& x) { return x.text == h.text; });
                if (!h.text.empty() && !dup) {
                    out.nbest.push_back(std::move(h));
                }
            }
            if (r) SherpaOnnxDestroyOfflineRecognizerResult(r);
            SherpaOnnxDestroyOfflineStream(streams[i]);
        }
        out.decodeMs = static_cast<float>(NowMs() - t0);
        return out;
    }

    std::string kind_;
    std::string modelId_;
    const SherpaOnnxOfflineRecognizer* recognizer_ = nullptr;
    bool supportsBias_ = false;
    bool upperHotwords_ = true;
    std::mutex mutex_;
    std::string hotwords_;
};

}  // namespace

std::unique_ptr<IEngine> CreateEngine(const nlohmann::json& model)
{
    const auto kind = model.value("engine", std::string{});
    if (kind == "transducer" || kind == "moonshine") {
        return std::make_unique<SherpaEngine>(kind);
    }
    return nullptr;
}

bool ReadModelConfig(const std::filesystem::path& modelDir, nlohmann::json& out, std::string* error)
{
    std::ifstream in(modelDir / "model.json");
    if (!in) {
        if (error) *error = "no model.json in " + PathUtf8(modelDir);
        return false;
    }
    try {
        out = nlohmann::json::parse(in);
    } catch (const nlohmann::json::exception& e) {
        if (error) *error = e.what();
        return false;
    }
    return true;
}

}  // namespace tvk::listener
