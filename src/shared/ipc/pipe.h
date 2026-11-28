// SPDX-License-Identifier: MIT
// Windows named pipe transport for the IPC messages, shared by the plugin (client) and the
// listener (server). Overlapped I/O, so a pending read never blocks a write.
#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "shared/ipc/messages.h"

namespace tvk::ipc {

class PipeChannel {
public:
    ~PipeChannel();
    PipeChannel(const PipeChannel&) = delete;
    PipeChannel& operator=(const PipeChannel&) = delete;

    // name without the \\.\pipe\ prefix, e.g. "Tinvaak-1234"
    static std::unique_ptr<PipeChannel> CreateServer(const std::string& name, std::string* error);
    static std::unique_ptr<PipeChannel> Connect(const std::string& name, int timeoutMs, std::string* error);

    bool WaitForClient(int timeoutMs);  // server only
    bool Send(const Message& m);        // thread safe
    // Next message within timeoutMs; nullopt on timeout or when the pipe broke (see Broken()).
    std::optional<Message> Receive(int timeoutMs);
    [[nodiscard]] bool Broken() const noexcept { return broken_; }
    [[nodiscard]] unsigned long LastError() const noexcept { return lastError_; }  // Win32 error that broke the pipe
    void Close();

private:
    PipeChannel() = default;
    bool ReadSome(int timeoutMs);

    void* handle_ = nullptr;     // HANDLE
    void* readEvent_ = nullptr;  // HANDLE
    void* writeEvent_ = nullptr; // HANDLE
    bool server_ = false;
    bool broken_ = false;
    unsigned long lastError_ = 0;
    std::mutex writeMutex_;
    FrameReader reader_;
    char buffer_[64 * 1024];
};

}  // namespace tvk::ipc
