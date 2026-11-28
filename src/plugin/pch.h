#pragma once

// Plugin precompiled header. Game headers live only in src/plugin.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <set>
#include <map>
#include <format>

#include <nlohmann/json.hpp>

#undef GetObject
#undef PlaySound

using namespace std::literals;
namespace logs = SKSE::log;
