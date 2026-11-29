// SPDX-License-Identifier: MIT
#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

namespace tvk {

// A form stored as plugin file name + local form ID, never a runtime form ID.
// Full plugins use the low 24 bits; light plugins (ESL) use the low 12 bits.
struct FormRef {
    std::string plugin;
    std::uint32_t id = 0;

    [[nodiscard]] bool Valid() const noexcept { return !plugin.empty(); }

    // Stable text key, plugin lowercased: "skyrim.esm|0x012FCD".
    [[nodiscard]] std::string Key() const;
    static std::optional<FormRef> FromKey(std::string_view key);

    friend bool operator==(const FormRef& a, const FormRef& b) noexcept;
    friend std::strong_ordering operator<=>(const FormRef& a, const FormRef& b) noexcept;
};

[[nodiscard]] std::string FormatFormId(std::uint32_t id);  // "0x012FCD" (at least 6 hex digits)
[[nodiscard]] std::optional<std::uint32_t> ParseFormId(std::string_view text);
[[nodiscard]] std::string ToLowerAscii(std::string_view text);
[[nodiscard]] bool IEquals(std::string_view a, std::string_view b) noexcept;

void to_json(nlohmann::json& j, const FormRef& f);
void from_json(const nlohmann::json& j, FormRef& f);

}  // namespace tvk
