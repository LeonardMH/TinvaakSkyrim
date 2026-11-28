// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>

namespace tvk::listener {

enum class LogLevel { Debug, Info, Warn, Error };

// Thread-safe file log with rotation (2 files of 5 MB), optionally echoed to stderr.
void OpenLog(const std::filesystem::path& dir, bool echo);
void Log(LogLevel level, std::string_view text);

template <class... A>
void Info(std::format_string<A...> f, A&&... a) { Log(LogLevel::Info, std::format(f, std::forward<A>(a)...)); }
template <class... A>
void Warn(std::format_string<A...> f, A&&... a) { Log(LogLevel::Warn, std::format(f, std::forward<A>(a)...)); }
template <class... A>
void Error(std::format_string<A...> f, A&&... a) { Log(LogLevel::Error, std::format(f, std::forward<A>(a)...)); }
template <class... A>
void Debug(std::format_string<A...> f, A&&... a) { Log(LogLevel::Debug, std::format(f, std::forward<A>(a)...)); }

[[nodiscard]] std::filesystem::path ExeDir();
[[nodiscard]] std::string ToUtf8(std::wstring_view w);
[[nodiscard]] std::wstring FromUtf8(std::string_view s);
[[nodiscard]] std::string PathUtf8(const std::filesystem::path& p);

inline double NowMs()
{
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

// Peak working set of this process in MB.
[[nodiscard]] double PeakMemoryMb();
// Process CPU time (user + kernel) in seconds.
[[nodiscard]] double ProcessCpuSeconds();

}  // namespace tvk::listener
