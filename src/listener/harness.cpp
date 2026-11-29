// SPDX-License-Identifier: MIT
// Recognition harness: runs every clip of a manifest through a model and the real matcher,
// and reports how often the right command came out, false triggers on chatter, and latency.
#include "listener/harness.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <numeric>
#include <random>

#include "core/match/matcher.h"
#include "core/persist/persist.h"
#include "listener/audio.h"
#include "listener/engine.h"
#include "listener/util.h"
#include "listener/vad.h"

namespace tvk::listener {

namespace {

struct ClipOutcome {
    std::string file;
    std::string text;
    std::string expectKind;  // empty: chatter
    nlohmann::json expect;
    std::vector<Hypo> heard;
    bool accepted = false;
    std::string gotKind;
    std::string gotTarget;
    std::string gotDescribe;
    bool correct = false;
    double decodeMs = 0.0;
    double audioSec = 0.0;
    double score = 0.0;
};

double Percentile(std::vector<double> v, double p)
{
    if (v.empty()) return 0.0;
    std::ranges::sort(v);
    const auto idx = static_cast<std::size_t>(std::clamp(p, 0.0, 1.0) * static_cast<double>(v.size() - 1) + 0.5);
    return v[idx];
}

void AddNoise(std::vector<float>& pcm, float snrDb, std::mt19937& rng)
{
    if (pcm.empty() || snrDb <= 0.0f) return;
    double energy = 0.0;
    for (float s : pcm) energy += static_cast<double>(s) * s;
    const double rms = std::sqrt(energy / static_cast<double>(pcm.size()));
    const double noiseRms = rms / std::pow(10.0, snrDb / 20.0);
    std::normal_distribution<float> dist(0.0f, static_cast<float>(noiseRms));
    // Pink-ish noise: a little low-pass on white noise, like fans and game ambience.
    float prev = 0.0f;
    for (auto& s : pcm) {
        const float w = dist(rng);
        prev = 0.7f * prev + 0.3f * w * 1.8f;
        s = std::clamp(s + prev, -1.0f, 1.0f);
    }
}

std::vector<float> TrimWithVad(Vad& vad, const std::vector<float>& pcm)
{
    vad.Reset();
    std::vector<float> padded(static_cast<std::size_t>(kSampleRate) / 4, 0.0f);  // 250 ms lead-in
    padded.insert(padded.end(), pcm.begin(), pcm.end());
    padded.insert(padded.end(), static_cast<std::size_t>(kSampleRate), 0.0f);    // 1 s tail
    vad.Accept(padded.data(), padded.size());
    vad.Flush();
    std::vector<float> out;
    while (auto seg = vad.Pop()) {
        out.insert(out.end(), seg->begin(), seg->end());
    }
    return out;
}

}  // namespace

Vocabulary VocabularyFromJson(const nlohmann::json& entries, const AliasTable& aliases)
{
    Vocabulary v;
    if (!entries.is_array()) return v;
    for (const auto& j : entries) {
        auto kind = EntryKindFromString(j.value("kind", std::string{}));
        if (!kind) continue;
        VocabEntry e;
        e.kind = *kind;
        e.display = j.value("display", std::string{});
        e.key = j.value("key", std::string{});
        if (j.contains("form") && j["form"].is_object()) e.form = j["form"].get<FormRef>();
        else if (auto f = FormRef::FromKey(e.key)) e.form = *f;
        e.words = j.value("words", 0);
        e.twoHanded = j.value("twoHanded", false);
        if (j.contains("concentration") && j["concentration"].is_boolean()) e.concentration = j["concentration"].get<bool>();
        e.handle = j.value("handle", 0u);
        for (const char* field : { "extraForms", "weakForms" }) {
            if (!j.contains(field) || !j[field].is_array()) continue;
            auto& out = std::string_view(field) == "weakForms" ? e.weakForms : e.extraForms;
            for (const auto& f : j[field]) {
                if (f.is_string()) out.push_back(f.get<std::string>());
            }
        }
        if (e.key.empty()) e.key = std::string(ToString(e.kind)) + ":" + e.display;
        v.Add(std::move(e));
    }
    v.Finalize(aliases, {});
    return v;
}

int RunHarness(const HarnessArgs& args)
{
    std::ifstream in(args.manifest);
    if (!in) {
        Error("cannot open manifest {}", PathUtf8(args.manifest));
        return 2;
    }
    nlohmann::json manifest;
    try {
        manifest = nlohmann::json::parse(in);
    } catch (const nlohmann::json::exception& e) {
        Error("bad manifest: {}", e.what());
        return 2;
    }
    const auto base = args.manifest.parent_path();
    AliasTable aliases;
    if (!args.aliases.empty()) {
        std::ifstream af(args.aliases);
        if (!af) {
            Error("cannot open aliases {}", PathUtf8(args.aliases));
            return 2;
        }
        aliases = persist::AliasesFromJson(nlohmann::json::parse(af, nullptr, false));
        std::size_t forms = 0;
        for (const auto& [k, list] : aliases) forms += list.size();
        Info("{} aliases for {} entries from {}", forms, aliases.size(), PathUtf8(args.aliases));
    }
    const Vocabulary vocab = VocabularyFromJson(manifest["vocabulary"], aliases);
    const CommandWords words;
    auto bias = vocab.BiasPhrases();
    for (auto& w : words.AllForms()) bias.push_back(w);

    // Load every clip once.
    struct Clip {
        std::string file;
        std::string text;
        nlohmann::json expect;
        std::vector<float> pcm;
    };
    std::vector<Clip> clips;
    std::mt19937 rng(1234);
    for (const auto& c : manifest["clips"]) {
        Clip clip{ c.value("file", std::string{}), c.value("text", std::string{}), c.value("expect", nlohmann::json{}), {} };
        std::string err;
        auto pcm = ReadAudioFile(base / FromUtf8(clip.file), &err);
        if (!pcm) {
            Warn("skipping {}: {}", clip.file, err);
            continue;
        }
        clip.pcm = std::move(*pcm);
        AddNoise(clip.pcm, args.noiseSnrDb, rng);
        clips.push_back(std::move(clip));
    }
    Info("{} clips, {} vocabulary entries, {} bias phrases", clips.size(), vocab.Entries().size(), bias.size());

    Vad vad;
    if (args.useVad) {
        std::string err;
        if (!vad.Load(args.modelsDir / "silero_vad.onnx", 0.5f, 0.25f, &err)) {
            Error("{}", err);
            return 2;
        }
    }

    nlohmann::json report = nlohmann::json::array();
    std::printf("\n%-55s %8s %8s %7s %9s %9s %8s %8s\n", "model", "correct", "of", "acc%", "falseTrig", "of", "p50 ms", "p95 ms");
    for (const auto& modelId : args.models) {
        const auto dir = args.modelsDir / FromUtf8(modelId);
        EngineConfig cfg;
        cfg.modelDir = dir;
        cfg.threads = args.threads;
        cfg.hotwordsScore = args.hotwordsScore;
        std::string err;
        if (!ReadModelConfig(dir, cfg.model, &err)) {
            Error("{}", err);
            continue;
        }
        auto engine = CreateEngine(cfg.model);
        if (!engine || !engine->Load(cfg, &err)) {
            Error("{}: {}", modelId, err);
            continue;
        }
        engine->SetBias(bias);

        std::vector<ClipOutcome> outcomes;
        std::vector<double> decodeMs;
        std::map<std::string, std::pair<int, int>> byKind;  // kind -> (correct, total)
        int commands = 0, correct = 0, chatter = 0, falseTriggers = 0;
        const double cpu0 = ProcessCpuSeconds();
        double audioTotal = 0.0;
        for (const auto& clip : clips) {
            const auto pcm = args.useVad ? TrimWithVad(vad, clip.pcm) : clip.pcm;
            ClipOutcome o;
            o.file = clip.file;
            o.text = clip.text;
            o.expectKind = clip.expect.is_object() ? clip.expect.value("kind", std::string{}) : "";
            o.expect = clip.expect;
            if (!pcm.empty()) {
                auto r = engine->Decode(pcm);
                o.heard = r.nbest;
                o.decodeMs = r.decodeMs;
                o.audioSec = r.audioSec;
                decodeMs.push_back(r.decodeMs);
                audioTotal += r.audioSec;
            }
            std::vector<Hypothesis> hyps;
            for (const auto& h : o.heard) hyps.push_back({ h.text, h.confidence });
            const auto m = Match(hyps, vocab, words, MatchSettings{});
            o.accepted = m.accepted;
            o.score = m.score;
            if (m.accepted) {
                o.gotKind = std::string(ToString(m.command->kind));
                o.gotTarget = m.command->target ? m.command->target->key : "";
                o.gotDescribe = m.command->Describe();
            }
            if (o.expectKind.empty()) {
                ++chatter;
                falseTriggers += o.accepted;
                o.correct = !o.accepted;
            } else {
                ++commands;
                bool ok = o.accepted && o.gotKind == o.expectKind;
                if (ok && clip.expect.contains("target")) ok = o.gotTarget == clip.expect["target"].get<std::string>();
                if (ok && clip.expect.contains("hand")) {
                    ok = m.command->hand && ToString(*m.command->hand) == clip.expect["hand"].get<std::string>();
                }
                if (ok && clip.expect.contains("words")) ok = m.command->target && m.command->target->words == clip.expect["words"].get<int>();
                if (ok && clip.expect.contains("follower")) {
                    ok = m.command->follower && m.command->follower->key == clip.expect["follower"].get<std::string>();
                }
                if (ok && clip.expect.contains("freeText")) ok = m.command->freeText == clip.expect["freeText"].get<std::string>();
                o.correct = ok;
                correct += ok;
                auto& k = byKind[o.expectKind];
                k.first += ok;
                k.second += 1;
            }
            outcomes.push_back(std::move(o));
        }
        const double cpu = ProcessCpuSeconds() - cpu0;
        const double acc = commands ? 100.0 * correct / commands : 0.0;
        std::printf("%-55s %8d %8d %6.1f%% %9d %9d %8.0f %8.0f\n", modelId.c_str(), correct, commands, acc, falseTriggers,
                    chatter, Percentile(decodeMs, 0.5), Percentile(decodeMs, 0.95));

        nlohmann::json kinds = nlohmann::json::object();
        for (const auto& [k, v] : byKind) kinds[k] = { { "correct", v.first }, { "total", v.second } };
        nlohmann::json misses = nlohmann::json::array();
        for (const auto& o : outcomes) {
            if (o.correct) continue;
            nlohmann::json heard = nlohmann::json::array();
            for (const auto& h : o.heard) heard.push_back({ { "text", h.text }, { "confidence", h.confidence }, { "biased", h.biased } });
            misses.push_back({ { "file", o.file }, { "said", o.text }, { "expect", o.expectKind },
                               { "expectTarget", o.expect.is_object() ? o.expect.value("target", std::string{}) : "" },
                               { "heard", heard }, { "accepted", o.accepted }, { "got", o.gotDescribe }, { "score", o.score } });
        }
        report.push_back({ { "model", modelId },
                           { "engine", engine->Name() },
                           { "threads", args.threads },
                           { "noiseSnrDb", args.noiseSnrDb },
                           { "hotwordsScore", args.hotwordsScore },
                           { "commands", commands },
                           { "correct", correct },
                           { "accuracy", acc },
                           { "chatter", chatter },
                           { "falseTriggers", falseTriggers },
                           { "decodeMsP50", Percentile(decodeMs, 0.5) },
                           { "decodeMsP95", Percentile(decodeMs, 0.95) },
                           { "realTimeFactor", audioTotal > 0 ? cpu / audioTotal : 0.0 },
                           { "peakMemoryMb", PeakMemoryMb() },
                           { "byKind", kinds },
                           { "misses", misses } });
    }
    std::printf("\n");

    if (!args.outDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(args.outDir, ec);
        auto name = args.manifest.stem().string();
        if (!args.label.empty()) name += "-" + args.label;
        const auto out = args.outDir / (name + ".json");
        std::ofstream f(out);
        f << report.dump(2);
        Info("results written to {}", PathUtf8(out));
    }
    return 0;
}

int RunMatch(const std::vector<std::string>& phrases, const std::filesystem::path& vocabulary,
             const std::filesystem::path& aliases)
{
    std::ifstream vf(vocabulary);
    if (!vf) {
        Error("cannot open vocabulary {}", PathUtf8(vocabulary));
        return 2;
    }
    auto vj = nlohmann::json::parse(vf, nullptr, false);
    if (vj.is_object() && vj.contains("vocabulary")) vj = vj["vocabulary"];  // a harness manifest
    AliasTable table;
    if (!aliases.empty()) {
        std::ifstream af(aliases);
        if (af) table = persist::AliasesFromJson(nlohmann::json::parse(af, nullptr, false));
    }
    const Vocabulary vocab = VocabularyFromJson(vj, table);
    const CommandWords words;
    for (const auto& phrase : phrases) {
        // "a | b" is two hypotheses (the listener sends the biased and the plain decode).
        std::vector<Hypothesis> hyps;
        for (std::size_t from = 0;;) {
            const auto bar = phrase.find('|', from);
            hyps.push_back({ phrase.substr(from, bar == std::string::npos ? std::string::npos : bar - from), 1.0f });
            if (bar == std::string::npos) break;
            from = bar + 1;
        }
        const auto m = Match(hyps, vocab, words, MatchSettings{});
        std::printf("\n\"%s\"\n  %s", phrase.c_str(), m.accepted ? "ACCEPTED" : "rejected");
        if (m.command) std::printf(": %s", m.command->Describe().c_str());
        std::printf("  (score %.3f, margin %.3f, bar %.3f)", m.score, m.margin, m.threshold);
        if (!m.reason.empty()) std::printf("  reason: %s", m.reason.c_str());
        std::printf("\n");
        const auto all = ParseAll(hyps, vocab, words);
        for (std::size_t i = 0; i < all.size() && i < 8; ++i) {
            const auto& c = all[i];
            std::printf("  %zu. %-48s %.3f%s%s prio %d  form \"%s\"\n", i + 1, c.command.Describe().c_str(), c.score,
                        c.exact ? " exact" : "", c.partialName ? " partial" : "", c.priority, c.matchedForm.c_str());
        }
    }
    return 0;
}

}  // namespace tvk::listener
