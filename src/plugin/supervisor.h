// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "shared/ipc/messages.h"
#include "shared/ipc/pipe.h"

namespace tvk::plugin {

struct ListenerConfig {
    std::filesystem::path exe;        // TinvaakListener.exe
    std::filesystem::path modelsDir;
    std::filesystem::path logDir;
    std::string modelId;
    int threads = 2;
    std::string device;
};

// Starts TinvaakListener.exe in a kill-on-close job object, keeps the pipe, watches the
// heartbeat and restarts after 1 s, 5 s and 30 s; after the third failure it stops and says why.
class Supervisor {
public:
    enum class State { Stopped, Starting, Ready, Restarting, Failed };

    ~Supervisor();

    void Start(const ListenerConfig& config);
    void Stop();          // sends Shutdown; the job object covers crashes
    void Restart();       // the menu's restart button
    bool Send(const ipc::Message& m);
    void KillListenerForTest();  // tests: simulates a crash

    [[nodiscard]] State GetState() const noexcept { return state_; }
    [[nodiscard]] std::string StatusText() const;
    [[nodiscard]] std::string EngineName() const;
    [[nodiscard]] int Restarts() const noexcept { return restarts_; }

    // Called on the reader thread for every message from the listener.
    std::function<void(const ipc::Message&)> onMessage;
    // Called on the reader thread when the listener is ready (send vocabulary and listening state).
    std::function<void()> onReady;

private:
    void Run();
    bool Launch(std::string* error);
    void KillProcess();

    ListenerConfig config_;
    std::thread thread_;
    std::atomic<bool> running_{ false };
    std::atomic<State> state_{ State::Stopped };
    std::atomic<bool> restartRequested_{ false };
    std::atomic<int> restarts_{ 0 };
    mutable std::mutex mutex_;
    std::unique_ptr<ipc::PipeChannel> channel_;
    std::string reason_;
    std::string engine_;
    void* process_ = nullptr;  // HANDLE
    void* job_ = nullptr;      // HANDLE
};

}  // namespace tvk::plugin
