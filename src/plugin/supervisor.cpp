// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/supervisor.h"

#include <windows.h>

namespace tvk::plugin {

namespace {

constexpr double kHeartbeatSec = 2.0;
constexpr double kSilenceLimitSec = 8.0;
constexpr int kBackoffMs[] = { 1000, 5000, 30000 };

std::wstring Quote(const std::wstring& s) { return L"\"" + s + L"\""; }

std::wstring Widen(const std::string& s)
{
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

double Seconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string PipeName() { return "Tinvaak-" + std::to_string(GetCurrentProcessId()); }

}  // namespace

Supervisor::~Supervisor() { Stop(); }

void Supervisor::Start(const ListenerConfig& config)
{
    Stop();
    config_ = config;
    running_ = true;
    restarts_ = 0;
    state_ = State::Starting;
    thread_ = std::thread([this] { Run(); });
}

void Supervisor::Stop()
{
    if (!running_.exchange(false)) {
        return;
    }
    {
        std::lock_guard lock(mutex_);
        if (channel_) channel_->Send(ipc::Shutdown{ "game closing" });
    }
    if (thread_.joinable()) thread_.join();
    KillProcess();
    state_ = State::Stopped;
}

void Supervisor::Restart()
{
    restartRequested_ = true;
    if (state_ == State::Failed) {
        restarts_ = 0;
        state_ = State::Restarting;
    }
}

bool Supervisor::Send(const ipc::Message& m)
{
    std::lock_guard lock(mutex_);
    return channel_ && state_ == State::Ready && channel_->Send(m);
}

void Supervisor::KillListenerForTest()
{
    std::lock_guard lock(mutex_);
    if (process_) TerminateProcess(static_cast<HANDLE>(process_), 9);
}

std::string Supervisor::StatusText() const
{
    std::lock_guard lock(mutex_);
    switch (state_.load()) {
    case State::Stopped: return "Stopped";
    case State::Starting: return "Starting";
    case State::Ready: return "Listening (" + engine_ + ")";
    case State::Restarting: return "Restarting: " + reason_;
    case State::Failed: return "Stopped: " + reason_;
    }
    return "";
}

std::string Supervisor::EngineName() const
{
    std::lock_guard lock(mutex_);
    return engine_;
}

void Supervisor::KillProcess()
{
    std::lock_guard lock(mutex_);
    channel_.reset();
    if (process_) {
        if (WaitForSingleObject(static_cast<HANDLE>(process_), 1500) == WAIT_TIMEOUT) {
            TerminateProcess(static_cast<HANDLE>(process_), 1);
        }
        CloseHandle(static_cast<HANDLE>(process_));
        process_ = nullptr;
    }
    if (job_) {
        CloseHandle(static_cast<HANDLE>(job_));  // kill-on-close
        job_ = nullptr;
    }
}

bool Supervisor::Launch(std::string* error)
{
    KillProcess();
    std::error_code ec;
    if (!std::filesystem::exists(config_.exe, ec)) {
        if (error) *error = "listener not found: " + config_.exe.string();
        return false;
    }
    const auto pipe = PipeName();
    std::wstring cmd = Quote(config_.exe.wstring());
    cmd += L" --pipe " + Widen(pipe);
    cmd += L" --models " + Quote(config_.modelsDir.wstring());
    cmd += L" --model " + Quote(Widen(config_.modelId));
    cmd += L" --threads " + std::to_wstring(config_.threads);
    cmd += L" --log " + Quote(config_.logDir.wstring());
    cmd += L" --parent " + std::to_wstring(GetCurrentProcessId());
    if (!config_.device.empty()) cmd += L" --device " + Quote(Widen(config_.device));

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    const auto workDir = config_.exe.parent_path().wstring();
    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE,
                                   CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                                   workDir.c_str(), &si, &pi);
    if (!ok) {
        if (error) *error = "could not start the listener (error " + std::to_string(GetLastError()) + ")";
        if (job) CloseHandle(job);
        return false;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) {
        logs::warn("listener: could not join the job object ({})", GetLastError());
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    {
        std::lock_guard lock(mutex_);
        process_ = pi.hProcess;
        job_ = job;
    }
    logs::info("listener started (pid {}): {}", pi.dwProcessId, config_.exe.string());

    std::string err;
    auto channel = ipc::PipeChannel::Connect(pipe, 15000, &err);
    if (!channel) {
        if (error) *error = err;
        return false;
    }
    // Hello first: protocol, engine, model.
    auto hello = channel->Receive(60000);  // model load can take a few seconds
    if (!hello) {
        if (error) *error = "the listener did not say hello";
        return false;
    }
    if (const auto* e = std::get_if<ipc::Error>(&*hello)) {
        if (error) *error = e->text;
        return false;
    }
    const auto* h = std::get_if<ipc::Hello>(&*hello);
    if (!h) {
        if (error) *error = "unexpected first message from the listener";
        return false;
    }
    if (h->protocol != ipc::kProtocolVersion) {
        if (error) *error = std::format("listener protocol {} does not match plugin protocol {}", h->protocol, ipc::kProtocolVersion);
        return false;
    }
    {
        std::lock_guard lock(mutex_);
        engine_ = h->engine + " / " + h->modelId;
        channel_ = std::move(channel);
    }
    logs::info("listener ready: {} {}", h->engine, h->modelId);
    return true;
}

void Supervisor::Run()
{
    int failures = 0;
    int quickDeaths = 0;
    while (running_) {
        state_ = restarts_ == 0 && failures == 0 ? State::Starting : State::Restarting;
        std::string err;
        if (!Launch(&err)) {
            {
                std::lock_guard lock(mutex_);
                reason_ = err;
            }
            logs::error("listener: {}", err);
            if (failures >= 3) {
                state_ = State::Failed;
                // Wait for the menu's restart button.
                while (running_ && !restartRequested_) std::this_thread::sleep_for(std::chrono::milliseconds(200));
                restartRequested_ = false;
                failures = 0;
                continue;
            }
            const int wait = kBackoffMs[std::min(failures, 2)];
            ++failures;
            for (int t = 0; t < wait && running_ && !restartRequested_; t += 100) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            restartRequested_ = false;
            continue;
        }
        state_ = State::Ready;
        failures = 0;
        const double readyAt = Seconds();
        if (onReady) onReady();

        double lastHeard = Seconds();
        double lastBeat = Seconds();
        std::uint32_t seq = 0;
        while (running_ && !restartRequested_) {
            std::optional<ipc::Message> msg;
            {
                // Receive outside the lock would race Close(); the channel is only replaced on this thread.
                ipc::PipeChannel* ch = nullptr;
                {
                    std::lock_guard lock(mutex_);
                    ch = channel_.get();
                }
                if (!ch) break;
                msg = ch->Receive(200);
                if (ch->Broken()) {
                    std::lock_guard lock(mutex_);
                    reason_ = std::format("pipe broke (error {})", ch->LastError());
                    break;
                }
            }
            const double now = Seconds();
            if (msg) {
                lastHeard = now;
                if (onMessage) onMessage(*msg);
            }
            if (now - lastBeat > kHeartbeatSec) {
                Send(ipc::Heartbeat{ ++seq });
                lastBeat = now;
            }
            if (now - lastHeard > kSilenceLimitSec) {
                std::lock_guard lock(mutex_);
                reason_ = "listener stopped responding";
                break;
            }
            if (process_ && WaitForSingleObject(static_cast<HANDLE>(process_), 0) == WAIT_OBJECT_0) {
                std::lock_guard lock(mutex_);
                reason_ = "listener exited";
                break;
            }
        }
        if (!running_) break;
        const bool asked = restartRequested_.exchange(false);
        ++restarts_;
        state_ = State::Restarting;
        KillProcess();
        // A listener that dies soon after starting counts as a failure: 1 s, 5 s, 30 s, then stop.
        if (!asked && Seconds() - readyAt < 30.0) {
            ++quickDeaths;
        } else {
            quickDeaths = 0;
        }
        if (quickDeaths > 3) {
            logs::error("listener: stopped after repeated failures ({})", reason_);
            state_ = State::Failed;
            while (running_ && !restartRequested_) std::this_thread::sleep_for(std::chrono::milliseconds(200));
            restartRequested_ = false;
            quickDeaths = 0;
            continue;
        }
        const int wait = asked ? 200 : kBackoffMs[std::clamp(quickDeaths - 1, 0, 2)];
        logs::warn("listener: restarting in {} ms ({}), restart {}", wait, reason_, restarts_.load());
        for (int t = 0; t < wait && running_; t += 100) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    KillProcess();
}

}  // namespace tvk::plugin
