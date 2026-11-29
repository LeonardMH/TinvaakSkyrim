// SPDX-License-Identifier: MIT
#include "core/persist/persist.h"

#include <fstream>
#include <sstream>
#include <system_error>

#include <nlohmann/json.hpp>

namespace tvk::persist {

namespace {

bool Fail(std::string* error, std::string what)
{
    if (error) *error = std::move(what);
    return false;
}

std::optional<nlohmann::json> ParseJson(std::string_view bytes, std::string* error)
{
    try {
        return nlohmann::json::parse(bytes, nullptr, true, true);
    } catch (const nlohmann::json::exception& e) {
        if (error) *error = e.what();
        return std::nullopt;
    }
}

}  // namespace

std::string EncodeCharacter(const CharacterData& data)
{
    nlohmann::json j{ { "recitals", data.recitals }, { "outfits", data.outfits }, { "maintained", data.maintained } };
    return j.dump();
}

bool DecodeCharacter(std::string_view bytes, std::uint32_t version, CharacterData& data, std::string* error)
{
    if (version == 0 || version > kCharacterVersion) {
        return Fail(error, "unsupported TVKR version " + std::to_string(version));
    }
    auto j = ParseJson(bytes, error);
    if (!j || !j->is_object()) {
        return Fail(error, error && !error->empty() ? *error : "TVKR is not an object");
    }
    data.recitals.clear();
    data.outfits.clear();
    data.maintained.clear();
    for (const auto& r : j->value("recitals", nlohmann::json::array())) data.recitals.push_back(r.get<Recital>());
    for (const auto& o : j->value("outfits", nlohmann::json::array())) data.outfits.push_back(o.get<Outfit>());
    // Added later in version 1: older saves have none.
    for (const auto& m : j->value("maintained", nlohmann::json::array())) {
        auto spell = m.get<MaintainedSpell>();
        if (spell.spell.Valid()) data.maintained.push_back(std::move(spell));
    }
    return true;
}

std::string EncodeLedger(const CharacterData& data)
{
    nlohmann::json prev = nlohmann::json::array();
    for (const auto& worn : data.previousOutfits) prev.push_back(worn);
    nlohmann::json j{ { "ledger", data.ledger }, { "previousOutfits", prev } };
    return j.dump();
}

bool DecodeLedger(std::string_view bytes, std::uint32_t version, CharacterData& data, std::string* error)
{
    if (version == 0 || version > kLedgerVersion) {
        return Fail(error, "unsupported TVKL version " + std::to_string(version));
    }
    auto j = ParseJson(bytes, error);
    if (!j || !j->is_object()) {
        return Fail(error, error && !error->empty() ? *error : "TVKL is not an object");
    }
    data.ledger = j->value("ledger", nlohmann::json::array()).get<UndoLedger>();
    data.previousOutfits.clear();
    for (const auto& worn : j->value("previousOutfits", nlohmann::json::array())) {
        std::vector<OutfitPiece> pieces;
        for (const auto& p : worn) pieces.push_back(p.get<OutfitPiece>());
        data.previousOutfits.push_back(std::move(pieces));
    }
    return true;
}

void to_json(nlohmann::json& j, const Library& l)
{
    j = nlohmann::json{ { "schema", Library::kSchema }, { "recitals", l.recitals }, { "outfits", l.outfits } };
}

void from_json(const nlohmann::json& j, Library& l)
{
    l = Library{};
    if (!j.is_object()) return;
    for (const auto& r : j.value("recitals", nlohmann::json::array())) l.recitals.push_back(r.get<Recital>());
    for (const auto& o : j.value("outfits", nlohmann::json::array())) l.outfits.push_back(o.get<Outfit>());
}

nlohmann::json AliasesToJson(const AliasTable& aliases) { return nlohmann::json{ { "schema", 1 }, { "aliases", aliases } }; }

AliasTable AliasesFromJson(const nlohmann::json& j)
{
    AliasTable out;
    if (!j.is_object()) return out;
    auto it = j.find("aliases");
    if (it == j.end() || !it->is_object()) return out;
    for (auto a = it->begin(); a != it->end(); ++a) {
        if (!a->is_array()) continue;
        auto& list = out[a.key()];
        for (const auto& s : *a) {
            if (s.is_string()) list.push_back(s.get<std::string>());
        }
    }
    return out;
}

bool WriteFileAtomic(const std::filesystem::path& path, std::string_view contents, std::string* error)
{
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return Fail(error, "cannot open " + tmp.string());
        out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        out.flush();
        if (!out) return Fail(error, "cannot write " + tmp.string());
    }
    if (std::filesystem::exists(path, ec)) {
        auto bak = path;
        bak += ".bak";
        std::filesystem::copy_file(path, bak, std::filesystem::copy_options::overwrite_existing, ec);
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return Fail(error, "cannot replace " + path.string());
    }
    return true;
}

std::optional<std::string> ReadFile(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::optional<nlohmann::json> ReadJsonFile(const std::filesystem::path& path, std::string* error)
{
    if (auto text = ReadFile(path)) {
        if (auto j = ParseJson(*text, error)) return j;
    }
    auto bak = path;
    bak += ".bak";
    if (auto text = ReadFile(bak)) {
        if (auto j = ParseJson(*text, error)) return j;
    }
    return std::nullopt;
}

}  // namespace tvk::persist
