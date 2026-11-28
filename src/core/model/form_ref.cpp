// SPDX-License-Identifier: MIT
#include "core/model/form_ref.h"

#include <algorithm>
#include <charconv>
#include <format>

#include <nlohmann/json.hpp>

namespace tvk {

namespace {
char LowerAscii(char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
}  // namespace

std::string ToLowerAscii(std::string_view text)
{
    std::string out(text);
    std::ranges::transform(out, out.begin(), LowerAscii);
    return out;
}

bool IEquals(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (LowerAscii(a[i]) != LowerAscii(b[i])) {
            return false;
        }
    }
    return true;
}

std::string FormatFormId(std::uint32_t id) { return std::format("0x{:06X}", id); }

std::optional<std::uint32_t> ParseFormId(std::string_view text)
{
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text.remove_prefix(2);
    }
    if (text.empty() || text.size() > 8) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::string FormRef::Key() const { return ToLowerAscii(plugin) + "|" + FormatFormId(id); }

std::optional<FormRef> FormRef::FromKey(std::string_view key)
{
    const auto bar = key.rfind('|');
    if (bar == std::string_view::npos || bar == 0) {
        return std::nullopt;
    }
    auto id = ParseFormId(key.substr(bar + 1));
    if (!id) {
        return std::nullopt;
    }
    return FormRef{ std::string(key.substr(0, bar)), *id };
}

bool operator==(const FormRef& a, const FormRef& b) noexcept { return a.id == b.id && IEquals(a.plugin, b.plugin); }

std::strong_ordering operator<=>(const FormRef& a, const FormRef& b) noexcept
{
    const auto la = ToLowerAscii(a.plugin);
    const auto lb = ToLowerAscii(b.plugin);
    if (auto c = la <=> lb; c != 0) {
        return c;
    }
    return a.id <=> b.id;
}

void to_json(nlohmann::json& j, const FormRef& f) { j = nlohmann::json{ { "plugin", f.plugin }, { "id", FormatFormId(f.id) } }; }

void from_json(const nlohmann::json& j, FormRef& f)
{
    f.plugin = j.value("plugin", std::string{});
    f.id = 0;
    if (auto it = j.find("id"); it != j.end()) {
        if (it->is_string()) {
            f.id = ParseFormId(it->get<std::string>()).value_or(0);
        } else if (it->is_number_unsigned() || it->is_number_integer()) {
            f.id = it->get<std::uint32_t>();
        }
    }
}

}  // namespace tvk
