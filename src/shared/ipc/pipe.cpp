// SPDX-License-Identifier: MIT
#ifdef _WIN32

#include "shared/ipc/pipe.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace tvk::ipc {

namespace {

std::wstring PipePath(const std::string& name)
{
    const std::string full = R"(\\.\pipe\)" + name;
    const int n = MultiByteToWideChar(CP_UTF8, 0, full.data(), static_cast<int>(full.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, full.data(), static_cast<int>(full.size()), w.data(), n);
    return w;
}

bool WaitIo(HANDLE h, OVERLAPPED& ov, DWORD timeoutMs, DWORD& bytes)
{
    const DWORD w = WaitForSingleObject(ov.hEvent, timeoutMs);
    if (w == WAIT_TIMEOUT) {
        return false;
    }
    return GetOverlappedResult(h, &ov, &bytes, FALSE) != 0;
}

}  // namespace

PipeChannel::~PipeChannel() { Close(); }

std::unique_ptr<PipeChannel> PipeChannel::CreateServer(const std::string& name, std::string* error)
{
    std::unique_ptr<PipeChannel> p(new PipeChannel());
    p->server_ = true;
    HANDLE h = CreateNamedPipeW(PipePath(name).c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 64 * 1024,
                                64 * 1024, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (error) *error = "CreateNamedPipe failed (" + std::to_string(GetLastError()) + ")";
        return nullptr;
    }
    p->handle_ = h;
    p->readEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    p->writeEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return p;
}

std::unique_ptr<PipeChannel> PipeChannel::Connect(const std::string& name, int timeoutMs, std::string* error)
{
    const auto path = PipePath(name);
    const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(timeoutMs);
    for (;;) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            std::unique_ptr<PipeChannel> p(new PipeChannel());
            p->handle_ = h;
            p->readEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            p->writeEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            return p;
        }
        const DWORD err = GetLastError();
        if (GetTickCount64() >= deadline) {
            if (error) *error = "cannot connect to the listener pipe (" + std::to_string(err) + ")";
            return nullptr;
        }
        if (err == ERROR_PIPE_BUSY) {
            WaitNamedPipeW(path.c_str(), 200);
        } else {
            Sleep(50);
        }
    }
}

bool PipeChannel::WaitForClient(int timeoutMs)
{
    if (!server_ || !handle_) return false;
    OVERLAPPED ov{};
    ov.hEvent = static_cast<HANDLE>(readEvent_);
    ResetEvent(ov.hEvent);
    if (ConnectNamedPipe(static_cast<HANDLE>(handle_), &ov)) {
        return true;
    }
    const DWORD err = GetLastError();
    if (err == ERROR_PIPE_CONNECTED) return true;
    if (err != ERROR_IO_PENDING) return false;
    DWORD bytes = 0;
    if (!WaitIo(static_cast<HANDLE>(handle_), ov, static_cast<DWORD>(timeoutMs), bytes)) {
        CancelIoEx(static_cast<HANDLE>(handle_), &ov);
        GetOverlappedResult(static_cast<HANDLE>(handle_), &ov, &bytes, TRUE);
        return false;
    }
    return true;
}

bool PipeChannel::Send(const Message& m)
{
    if (!handle_ || broken_) return false;
    const auto frame = Frame(m);
    std::lock_guard lock(writeMutex_);
    OVERLAPPED ov{};
    ov.hEvent = static_cast<HANDLE>(writeEvent_);
    ResetEvent(ov.hEvent);
    DWORD written = 0;
    if (!WriteFile(static_cast<HANDLE>(handle_), frame.data(), static_cast<DWORD>(frame.size()), &written, &ov)) {
        const DWORD err = GetLastError();
        if (err != ERROR_IO_PENDING) {
            lastError_ = err;
            broken_ = true;
            return false;
        }
        if (!WaitIo(static_cast<HANDLE>(handle_), ov, 5000, written)) {
            lastError_ = GetLastError();
            CancelIoEx(static_cast<HANDLE>(handle_), &ov);
            GetOverlappedResult(static_cast<HANDLE>(handle_), &ov, &written, TRUE);
            broken_ = true;
            return false;
        }
    }
    return written == frame.size();
}

bool PipeChannel::ReadSome(int timeoutMs)
{
    const HANDLE h = static_cast<HANDLE>(handle_);
    OVERLAPPED ov{};
    ov.hEvent = static_cast<HANDLE>(readEvent_);
    ResetEvent(ov.hEvent);
    DWORD got = 0;
    if (ReadFile(h, buffer_, sizeof(buffer_), &got, &ov)) {
        reader_.Append(buffer_, got);
        return got > 0;
    }
    DWORD err = GetLastError();
    if (err == ERROR_MORE_DATA) {
        GetOverlappedResult(h, &ov, &got, FALSE);
        reader_.Append(buffer_, got);
        return true;
    }
    if (err != ERROR_IO_PENDING) {
        lastError_ = err;
        broken_ = true;
        return false;
    }
    if (WaitForSingleObject(ov.hEvent, static_cast<DWORD>(timeoutMs)) == WAIT_TIMEOUT) {
        // Cancel, then collect the real outcome: the read may have completed meanwhile.
        CancelIoEx(h, &ov);
    }
    if (GetOverlappedResult(h, &ov, &got, TRUE)) {
        reader_.Append(buffer_, got);
        return got > 0;
    }
    err = GetLastError();
    if (err == ERROR_OPERATION_ABORTED) {
        return false;  // our own timeout
    }
    if (err == ERROR_MORE_DATA) {
        reader_.Append(buffer_, got);
        return true;
    }
    lastError_ = err;
    broken_ = true;
    return false;
}

std::optional<Message> PipeChannel::Receive(int timeoutMs)
{
    if (!handle_) return std::nullopt;
    const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(timeoutMs < 0 ? 0 : timeoutMs);
    for (;;) {
        while (auto body = reader_.Next()) {
            if (auto m = FromJson(*body)) {
                return m;
            }
            // a malformed message is skipped
        }
        if (reader_.Broken()) broken_ = true;
        if (broken_) return std::nullopt;
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) return std::nullopt;
        ReadSome(static_cast<int>(deadline - now));
    }
}

void PipeChannel::Close()
{
    if (handle_) {
        if (server_) DisconnectNamedPipe(static_cast<HANDLE>(handle_));
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
    if (readEvent_) {
        CloseHandle(static_cast<HANDLE>(readEvent_));
        readEvent_ = nullptr;
    }
    if (writeEvent_) {
        CloseHandle(static_cast<HANDLE>(writeEvent_));
        writeEvent_ = nullptr;
    }
}

}  // namespace tvk::ipc

#endif  // _WIN32
