// SPDX-License-Identifier: MIT
#include "listener/util.h"

#include <cstdio>
#include <fstream>
#include <mutex>

#include <windows.h>
#include <psapi.h>

namespace tvk::listener {

namespace {

constexpr std::uintmax_t kMaxLogBytes = 5u * 1024u * 1024u;

struct LogState {
    std::mutex mutex;
    std::ofstream file;
    std::filesystem::path path;
    bool echo = true;
    std::uintmax_t written = 0;
} g_log;

const char* LevelName(LogLevel l)
{
    switch (l) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warn: return "warn";
    case LogLevel::Error: return "error";
    }
    return "info";
}

void RotateLocked()
{
    g_log.file.close();
    std::error_code ec;
    auto old = g_log.path;
    old.replace_extension(".1.log");
    std::filesystem::remove(old, ec);
    std::filesystem::rename(g_log.path, old, ec);
    g_log.file.open(g_log.path, std::ios::out | std::ios::trunc);
    g_log.written = 0;
}

}  // namespace

void OpenLog(const std::filesystem::path& dir, bool echo)
{
    std::lock_guard lock(g_log.mutex);
    g_log.echo = echo;
    if (dir.empty()) {
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    g_log.path = dir / "TinvaakListener.log";
    if (std::filesystem::exists(g_log.path, ec) && std::filesystem::file_size(g_log.path, ec) > kMaxLogBytes) {
        RotateLocked();
    } else {
        // Append: a restarted listener must not erase why the last one stopped.
        g_log.file.open(g_log.path, std::ios::out | std::ios::app);
        g_log.written = std::filesystem::exists(g_log.path, ec) ? std::filesystem::file_size(g_log.path, ec) : 0;
        g_log.file << "----" << std::endl;
    }
}

void Log(LogLevel level, std::string_view text)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    const auto line = std::format("[{:02}:{:02}:{:02}.{:03}] [{}] {}\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                                  LevelName(level), text);
    std::lock_guard lock(g_log.mutex);
    if (g_log.file.is_open()) {
        g_log.file << line;
        g_log.file.flush();
        g_log.written += line.size();
        if (g_log.written > kMaxLogBytes) {
            RotateLocked();
        }
    }
    if (g_log.echo) {
        std::fputs(line.c_str(), stderr);
    }
}

std::filesystem::path ExeDir()
{
    wchar_t buf[MAX_PATH * 2]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return std::filesystem::path(std::wstring(buf, n)).parent_path();
}

std::string ToUtf8(std::wstring_view w)
{
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring FromUtf8(std::string_view s)
{
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string PathUtf8(const std::filesystem::path& p) { return ToUtf8(p.wstring()); }

double PeakMemoryMb()
{
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
    return 0.0;
}

double ProcessCpuSeconds()
{
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0.0;
    auto toSec = [](const FILETIME& f) {
        ULARGE_INTEGER v;
        v.LowPart = f.dwLowDateTime;
        v.HighPart = f.dwHighDateTime;
        return static_cast<double>(v.QuadPart) / 1e7;
    };
    return toSec(k) + toSec(u);
}

}  // namespace tvk::listener
