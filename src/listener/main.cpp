// SPDX-License-Identifier: MIT
// TinvaakListener: microphone, voice activity detection and speech recognition for Tinvaak.
// Started and stopped by Tinvaak.dll; also runs on its own for --harness, --record and --list-devices.
#include <windows.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "sherpa-onnx/c-api/c-api.h"

#include "listener/audio.h"
#include "listener/harness.h"
#include "listener/pipeline.h"
#include "listener/util.h"
#include "listener/vad.h"
#include "shared/ipc/pipe.h"

using namespace tvk;
using namespace tvk::listener;

namespace {

constexpr const char* kVersion = "0.1.0";

struct Args {
    std::map<std::string, std::vector<std::string>> named;
    std::vector<std::string> positional;

    [[nodiscard]] bool Has(const std::string& k) const { return named.contains(k); }
    [[nodiscard]] std::string Get(const std::string& k, std::string fallback = {}) const
    {
        auto it = named.find(k);
        return it == named.end() || it->second.empty() ? fallback : it->second.back();
    }
};

Args Parse(int argc, wchar_t** argv)
{
    static const std::set<std::string> flags = { "--list-devices", "--version", "--no-vad", "--no-mic", "--help" };
    Args a;
    for (int i = 1; i < argc; ++i) {
        std::string s = ToUtf8(argv[i]);
        if (s.starts_with("--")) {
            if (flags.contains(s) || i + 1 >= argc) {
                a.named[s];
            } else {
                a.named[s].push_back(ToUtf8(argv[++i]));
            }
        } else {
            a.positional.push_back(std::move(s));
        }
    }
    return a;
}

void Usage()
{
    std::puts(
        "TinvaakListener - speech recognition for Tinvaak\n"
        "  --pipe NAME [--model ID] [--models DIR] [--threads N] [--device NAME] [--log DIR] [--parent PID]\n"
        "       run for the plugin (it starts this itself)\n"
        "  --harness MANIFEST --model ID [--model ID ...] [--out DIR] [--noise SNR_DB] [--no-vad]\n"
        "       score recognition on recorded clips\n"
        "  --record MANIFEST OUT_DIR [--device NAME]\n"
        "       record yourself saying each phrase of a manifest, writing OUT_DIR/manifest.json\n"
        "  --list-devices   list microphones\n"
        "  --version");
}

std::filesystem::path ModelsDir(const Args& a)
{
    if (a.Has("--models")) return FromUtf8(a.Get("--models"));
    return ExeDir() / "models";
}

bool ParentAlive(DWORD pid)
{
    if (pid == 0) return true;
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!h) return false;
    const bool alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return alive;
}

int RunForPlugin(const Args& a)
{
    const auto pipeName = a.Get("--pipe");
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    const DWORD parent = static_cast<DWORD>(std::stoul(a.Get("--parent", "0")));

    std::string err;
    auto channel = ipc::PipeChannel::CreateServer(pipeName, &err);
    if (!channel) {
        Error("{}", err);
        return 3;
    }
    if (!channel->WaitForClient(20000)) {
        Error("the plugin did not connect");
        return 3;
    }
    Info("plugin connected on {}", pipeName);

    PipelineOptions opt;
    opt.modelsDir = ModelsDir(a);
    opt.modelId = a.Get("--model", "sherpa-onnx-zipformer-small-en-2023-06-26");
    opt.threads = std::stoi(a.Get("--threads", "2"));
    opt.device = a.Get("--device");
    opt.openMicrophone = !a.Has("--no-mic");
    Pipeline pipeline([&](const ipc::Message& m) { channel->Send(m); });
    if (!pipeline.Start(opt, &err)) {
        Error("{}", err);
        channel->Send(ipc::Error{ "model", err });
        channel->Send(ipc::Shutdown{ err });
        return 4;
    }
    channel->Send(ipc::Hello{ ipc::kProtocolVersion, pipeline.EngineName(), pipeline.ModelId(), kVersion, kSampleRate });

    std::uint32_t seq = 0;
    double lastBeat = NowMs();
    double lastHeard = NowMs();
    for (;;) {
        auto msg = channel->Receive(250);
        if (channel->Broken()) {
            Info("pipe closed (error {}); exiting", channel->LastError());
            break;
        }
        const double now = NowMs();
        if (msg) {
            lastHeard = now;
            bool quit = false;
            std::visit(
                [&](const auto& m) {
                    using T = std::decay_t<decltype(m)>;
                    if constexpr (std::is_same_v<T, ipc::SetVocabulary>) {
                        Info("vocabulary {}: {} phrases", m.generation, m.phrases.size());
                        pipeline.SetVocabulary(m.generation, m.phrases);
                    } else if constexpr (std::is_same_v<T, ipc::SetListening>) {
                        pipeline.SetListening(m.pushToTalk, m.active, m.vadSensitivity);
                    } else if constexpr (std::is_same_v<T, ipc::PushToTalk>) {
                        pipeline.PushToTalk(m.down);
                    } else if constexpr (std::is_same_v<T, ipc::InjectClip>) {
                        pipeline.InjectClip(m.path);
                    } else if constexpr (std::is_same_v<T, ipc::TeachStart>) {
                        pipeline.Teach(m.key, m.takes);
                    } else if constexpr (std::is_same_v<T, ipc::SetLevelMeter>) {
                        pipeline.SetLevelMeter(m.enabled);
                    } else if constexpr (std::is_same_v<T, ipc::ListDevices>) {
                        channel->Send(pipeline.GetDevices());
                    } else if constexpr (std::is_same_v<T, ipc::SetDevice>) {
                        pipeline.SetDevice(m.name);
                    } else if constexpr (std::is_same_v<T, ipc::Shutdown>) {
                        Info("shutdown: {}", m.reason);
                        quit = true;
                    }
                },
                *msg);
            if (quit) break;
        }
        if (now - lastBeat >= 2000.0) {
            channel->Send(ipc::Heartbeat{ ++seq });
            lastBeat = now;
        }
        if (now - lastHeard > 15000.0) {
            Warn("no message from the plugin for 15 s; exiting");
            break;
        }
        if (!ParentAlive(parent)) {
            Info("game exited; exiting");
            break;
        }
    }
    pipeline.Stop();
    channel->Close();
    return 0;
}

int RunRecord(const Args& a)
{
    if (a.positional.size() < 2) {
        Usage();
        return 2;
    }
    const std::filesystem::path manifestPath = FromUtf8(a.positional[0]);
    const std::filesystem::path outDir = FromUtf8(a.positional[1]);
    std::ifstream in(manifestPath);
    if (!in) {
        Error("cannot open {}", a.positional[0]);
        return 2;
    }
    auto manifest = nlohmann::json::parse(in);
    // One take per distinct phrase.
    std::vector<nlohmann::json> prompts;
    std::set<std::string> seen;
    for (const auto& c : manifest["clips"]) {
        const auto text = c.value("text", std::string{});
        if (!text.empty() && seen.insert(text).second) prompts.push_back(c);
    }
    Vad vad;
    std::string err;
    if (!vad.Load(ModelsDir(a) / "silero_vad.onnx", 0.5f, 0.6f, &err)) {
        Error("{}", err);
        return 2;
    }
    AudioCapture mic;
    if (!mic.Start(a.Get("--device"), &err)) {
        Error("{}", err);
        return 2;
    }
    std::printf("\nRecording %zu phrases with %s. Say each phrase after it appears; pause after it.\n"
                "Press Enter to start, or type q then Enter at any prompt to stop early.\n",
                prompts.size(), mic.DeviceName().c_str());
    std::string line;
    std::getline(std::cin, line);
    nlohmann::json clips = nlohmann::json::array();
    std::filesystem::create_directories(outDir / "clips");
    for (std::size_t i = 0; i < prompts.size(); ++i) {
        const auto text = prompts[i].value("text", std::string{});
        std::printf("[%zu/%zu]  Say:  %s\n", i + 1, prompts.size(), text.c_str());
        vad.Reset();
        mic.Discard();
        std::optional<std::vector<float>> seg;
        const double deadline = NowMs() + 10000.0;
        while (!seg && NowMs() < deadline) {
            auto s = mic.Read(50);
            vad.Accept(s.data(), s.size());
            seg = vad.Pop();
        }
        if (!seg) {
            std::printf("   (no speech heard; Enter to retry, s to skip, q to quit) ");
            std::getline(std::cin, line);
            if (line == "q") break;
            if (line != "s") --i;
            continue;
        }
        const auto file = std::format("clips/{:04}.wav", i + 1);
        WriteWav(outDir / file, *seg);
        auto clip = prompts[i];
        clip["file"] = file;
        clip.erase("voice");
        clip.erase("rate");
        clips.push_back(clip);
    }
    nlohmann::json out{ { "name", "recorded" }, { "vocabulary", manifest["vocabulary"] }, { "clips", clips } };
    std::ofstream(outDir / "manifest.json") << out.dump(1);
    std::printf("\nSaved %zu clips and %s\n", clips.size(), PathUtf8(outDir / "manifest.json").c_str());
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    const auto a = Parse(argc, argv);
    if (a.Has("--version")) {
        std::printf("TinvaakListener %s (sherpa-onnx %s)\n", kVersion, SherpaOnnxGetVersionStr());
        return 0;
    }
    if (a.Has("--help") || argc < 2) {
        Usage();
        return argc < 2 ? 2 : 0;
    }
    if (a.Has("--list-devices")) {
        for (const auto& d : AudioCapture::ListDevices()) std::printf("%s\n", d.c_str());
        return 0;
    }
    const bool forPlugin = a.Has("--pipe");
    OpenLog(a.Has("--log") ? std::filesystem::path(FromUtf8(a.Get("--log"))) : std::filesystem::path{}, !forPlugin);
    Info("TinvaakListener {} (sherpa-onnx {})", kVersion, SherpaOnnxGetVersionStr());
    try {
        if (forPlugin) return RunForPlugin(a);
        if (a.Has("--harness")) {
            HarnessArgs h;
            h.manifest = FromUtf8(a.Get("--harness"));
            h.modelsDir = ModelsDir(a);
            if (auto it = a.named.find("--model"); it != a.named.end()) h.models = it->second;
            if (h.models.empty()) h.models.push_back("sherpa-onnx-zipformer-small-en-2023-06-26");
            h.outDir = a.Has("--out") ? std::filesystem::path(FromUtf8(a.Get("--out"))) : h.manifest.parent_path() / "results";
            h.threads = std::stoi(a.Get("--threads", "2"));
            h.noiseSnrDb = std::stof(a.Get("--noise", "0"));
            h.useVad = !a.Has("--no-vad");
            h.hotwordsScore = std::stof(a.Get("--hotwords-score", "3.5"));
            h.label = a.Get("--label");
            return RunHarness(h);
        }
        if (a.Has("--record")) {
            Args r = a;
            r.positional.insert(r.positional.begin(), a.Get("--record"));
            return RunRecord(r);
        }
    } catch (const std::exception& e) {
        Error("fatal: {}", e.what());
        return 1;
    }
    Usage();
    return 2;
}
