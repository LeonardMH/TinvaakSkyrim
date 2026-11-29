// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/exec/executor.h"
#include "core/model/outfit.h"
#include "core/model/recital.h"
#include "core/vocab/vocabulary.h"

namespace tvk::persist {

// Four-character codes, the same values MSVC gives multi-character literals like 'TVKR'.
constexpr std::uint32_t FourCC(const char (&s)[5]) noexcept
{
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) << 24) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 8) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[3]));
}

inline constexpr std::uint32_t kPluginId = FourCC("TVAK");
inline constexpr std::uint32_t kRecordCharacter = FourCC("TVKR");  // recitals, outfits, maintained spells
inline constexpr std::uint32_t kRecordLedger = FourCC("TVKL");     // undo ledger and previous outfits
inline constexpr std::uint32_t kCharacterVersion = 1;
inline constexpr std::uint32_t kLedgerVersion = 1;

// Co-save record payloads (UTF-8 JSON, versioned by the record version).
[[nodiscard]] std::string EncodeCharacter(const CharacterData& data);
bool DecodeCharacter(std::string_view bytes, std::uint32_t version, CharacterData& data, std::string* error = nullptr);
[[nodiscard]] std::string EncodeLedger(const CharacterData& data);
bool DecodeLedger(std::string_view bytes, std::uint32_t version, CharacterData& data, std::string* error = nullptr);

// Shared library of recitals and outfits (library.json).
struct Library {
    static constexpr int kSchema = 1;
    std::vector<Recital> recitals;
    std::vector<Outfit> outfits;
};
void to_json(nlohmann::json& j, const Library& l);
void from_json(const nlohmann::json& j, Library& l);

// Aliases and taught pronunciations (aliases.json).
[[nodiscard]] nlohmann::json AliasesToJson(const AliasTable& aliases);
[[nodiscard]] AliasTable AliasesFromJson(const nlohmann::json& j);

// Atomic file write: <name>.tmp, flush, keep one <name>.bak of the old file, then replace.
bool WriteFileAtomic(const std::filesystem::path& path, std::string_view contents, std::string* error = nullptr);
[[nodiscard]] std::optional<std::string> ReadFile(const std::filesystem::path& path);

// Reads a JSON file; falls back to <name>.bak if the main file is missing or corrupt.
[[nodiscard]] std::optional<nlohmann::json> ReadJsonFile(const std::filesystem::path& path, std::string* error = nullptr);

}  // namespace tvk::persist
