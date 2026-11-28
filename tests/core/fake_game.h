// SPDX-License-Identifier: MIT
// A fake game for unit tests: hands, voice slot, inventory, magicka with regen, timed effects,
// outfits, followers and a clock the test advances.
#pragma once

#include <algorithm>
#include <format>
#include <map>
#include <string>
#include <vector>

#include "core/exec/game_adapter.h"

namespace tvk::test {

inline FormRef F(std::uint32_t id, std::string plugin = "Skyrim.esm") { return FormRef{ std::move(plugin), id }; }

struct FakeEffect {
    EffectInstance inst;
    double start = 0.0;
    std::uint32_t target = 0;  // 0 = player
};

class FakeGame : public IGameAdapter {
public:
    // ---- state the tests set up and inspect
    double now = 100.0;
    PlayerStatus status{ 200, 200, 100, 100, 100, 100, false, false, false, false, 0.0f };
    float magickaRegenPerSec = 0.0f;
    std::map<std::string, SpellInfo> spells;  // by form key
    std::map<std::string, bool> known;
    std::map<std::string, int> shoutWords;
    std::map<std::string, int> inventory;     // form key -> count
    std::vector<PotionInfo> potions;
    std::vector<OutfitPiece> worn;
    std::vector<FollowerInfo> followers;
    std::map<std::string, float> missingAv;
    bool wordOfPower = false;
    std::vector<FormRef> booksRead;
    HandsSnapshot hands;
    double busyUntil = 0.0;
    bool concentrating = false;
    std::vector<FakeEffect> effects;
    std::vector<std::string> calls;
    std::vector<std::string> notes;
    std::map<std::string, float> xp;          // spell key -> XP awarded
    std::uint64_t nextToken = 1;
    float nativeCastDelay = 0.5f;

    // ---- helpers
    SpellInfo& AddSpell(std::uint32_t id, std::string name, float cost, float duration = 60.0f,
                        SpellCategory cat = SpellCategory::Spell, Delivery delivery = Delivery::Self,
                        CastingType casting = CastingType::FireAndForget, std::string plugin = "Skyrim.esm")
    {
        SpellInfo s;
        s.form = F(id, std::move(plugin));
        s.name = std::move(name);
        s.category = cat;
        s.casting = casting;
        s.delivery = delivery;
        s.magickaCost = cost;
        s.duration = duration;
        known[s.form.Key()] = true;
        return spells[s.form.Key()] = s;
    }

    void Advance(double sec)
    {
        now += sec;
        status.magicka = std::min(status.magickaMax, status.magicka + magickaRegenPerSec * static_cast<float>(sec));
        std::erase_if(effects, [&](const FakeEffect& e) { return e.inst.duration > 0.0f && now - e.start >= e.inst.duration; });
    }

    int ActiveCount(const FormRef& src, std::uint32_t target = 0) const
    {
        return static_cast<int>(std::ranges::count_if(effects, [&](const FakeEffect& e) { return e.inst.source == src && e.target == target; }));
    }

    void ApplyEffect(const FormRef& src, float duration, std::uint32_t target = 0)
    {
        FakeEffect e;
        e.inst.source = src;
        e.inst.token = nextToken++;
        e.inst.duration = duration;
        e.start = now;
        e.target = target;
        effects.push_back(e);
    }

    bool Called(std::string_view prefix) const
    {
        return std::ranges::any_of(calls, [&](const std::string& c) { return c.starts_with(prefix); });
    }

    // ---- IGameAdapter
    double Now() const override { return now; }
    PlayerStatus GetStatus() override { return status; }

    std::optional<SpellInfo> GetSpell(const FormRef& f) override
    {
        auto it = spells.find(f.Key());
        return it == spells.end() ? std::nullopt : std::optional<SpellInfo>(it->second);
    }
    bool PlayerKnows(const FormRef& f) override { return known.contains(f.Key()) && known[f.Key()]; }
    int ShoutWordsUnlocked(const FormRef& f) override { return shoutWords.contains(f.Key()) ? shoutWords[f.Key()] : 0; }
    HandsSnapshot GetHands() override { return hands; }
    ActionResult RestoreHands(const HandsSnapshot& h) override
    {
        calls.push_back("RestoreHands");
        hands = h;
        return ActionResult::Ok();
    }
    ActionResult EquipSpell(const FormRef& f, Hand hand) override
    {
        calls.push_back(std::format("EquipSpell {} {}", f.Key(), ToString(hand)));
        if (hand == Hand::Left || hand == Hand::Both) { hands.left = f; hands.leftIsSpell = true; }
        if (hand == Hand::Right || hand == Hand::Both) { hands.right = f; hands.rightIsSpell = true; }
        return ActionResult::Ok();
    }
    ActionResult EquipVoice(const FormRef& f) override
    {
        calls.push_back("EquipVoice " + f.Key());
        hands.voice = f;
        return ActionResult::Ok();
    }
    ActionResult FireShout(const FormRef& f, int words) override
    {
        calls.push_back(std::format("FireShout {} {}", f.Key(), words));
        busyUntil = now + 0.3 * words;
        status.shoutCooldown = 5.0f * static_cast<float>(words);
        return ActionResult::Ok();
    }
    ActionResult UsePower(const FormRef& f) override
    {
        calls.push_back("UsePower " + f.Key());
        busyUntil = now + 0.5;
        if (auto s = GetSpell(f)) ApplyEffect(f, s->duration);
        return ActionResult::Ok();
    }
    ActionResult CastNative(const FormRef& f, Hand hand) override
    {
        calls.push_back(std::format("CastNative {} {}", f.Key(), ToString(hand)));
        auto s = GetSpell(f);
        if (!s) return ActionResult::Fail("unknown");
        if (status.magicka < s->magickaCost) return ActionResult::Fail("Not enough magicka");
        status.magicka -= s->magickaCost;
        busyUntil = now + nativeCastDelay;
        if (s->duration > 0.0f) ApplyEffect(f, s->duration);
        return ActionResult::Ok();
    }
    ActionResult StartConcentration(const FormRef& f, Hand hand) override
    {
        calls.push_back(std::format("StartConcentration {} {}", f.Key(), ToString(hand)));
        concentrating = true;
        return ActionResult::Ok();
    }
    ActionResult StopConcentration() override
    {
        calls.push_back("StopConcentration");
        concentrating = false;
        return ActionResult::Ok();
    }
    bool IsConcentrating() override { return concentrating; }
    ActionResult CastQuick(const FormRef& f, Hand hand, std::uint32_t target, float mult, bool awardXp) override
    {
        calls.push_back(std::format("CastQuick {} {} {} {:.2f}", f.Key(), ToString(hand), target, mult));
        auto s = GetSpell(f);
        if (!s) return ActionResult::Fail("unknown");
        const float cost = s->magickaCost * mult;
        if (status.magicka + 0.01f < cost) return ActionResult::Fail("Not enough magicka");
        status.magicka -= cost;
        if (awardXp) xp[f.Key()] += 1.0f;
        if (s->duration > 0.0f) ApplyEffect(f, s->duration, target);
        return ActionResult::Ok();
    }
    bool IsBusy() override { return now < busyUntil; }
    void AdjustMagicka(float damage) override
    {
        calls.push_back(std::format("AdjustMagicka {:.1f}", damage));
        status.magicka -= damage;
    }

    bool IsEquipped(const FormRef& item, Hand hand) override { return hand == Hand::Left ? hands.left == item : hands.right == item; }
    int ItemCount(const FormRef& item) override { return inventory.contains(item.Key()) ? inventory[item.Key()] : 0; }
    ActionResult EquipItem(const FormRef& item, Hand hand, const std::string&) override
    {
        calls.push_back(std::format("EquipItem {} {}", item.Key(), ToString(hand)));
        if (ItemCount(item) <= 0) return ActionResult::Fail("not carried");
        if (hand == Hand::Left) { hands.left = item; hands.leftIsSpell = false; }
        else { hands.right = item; hands.rightIsSpell = false; }
        return ActionResult::Ok();
    }
    ActionResult UnequipItem(const FormRef& item) override
    {
        calls.push_back("UnequipItem " + item.Key());
        if (hands.left == item) hands.left = {};
        if (hands.right == item) hands.right = {};
        return ActionResult::Ok();
    }
    ActionResult EquipTorch() override
    {
        calls.push_back("EquipTorch");
        return ActionResult::Ok();
    }
    ActionResult ClearHands() override
    {
        calls.push_back("ClearHands");
        hands.left = {};
        hands.right = {};
        return ActionResult::Ok();
    }
    ActionResult UseScroll(const FormRef& f, Hand) override
    {
        calls.push_back("UseScroll " + f.Key());
        if (ItemCount(f) <= 0) return ActionResult::Fail("none");
        --inventory[f.Key()];
        return ActionResult::Ok();
    }
    ActionResult Consume(const FormRef& f) override
    {
        calls.push_back("Consume " + f.Key());
        if (ItemCount(f) <= 0) return ActionResult::Fail("none carried");
        --inventory[f.Key()];
        for (auto& p : potions) {
            if (p.form == f) {
                --p.count;
                for (const auto& e : p.effects) {
                    if (e.duration > 0.0f) ApplyEffect(f, e.duration);
                }
            }
        }
        return ActionResult::Ok();
    }
    ActionResult ApplyPoison(const FormRef& f, Hand hand) override
    {
        calls.push_back(std::format("ApplyPoison {} {}", f.Key(), ToString(hand)));
        return ActionResult::Ok();
    }
    std::vector<PotionInfo> GetPotions() override { return potions; }
    float ActorValueMissing(const std::string& av) override { return missingAv.contains(av) ? missingAv[av] : 0.0f; }

    std::vector<EffectInstance> GetEffectsFrom(const FormRef& src) override
    {
        std::vector<EffectInstance> out;
        for (const auto& e : effects) {
            if (e.inst.source == src && e.target == 0) {
                auto i = e.inst;
                i.elapsed = static_cast<float>(now - e.start);
                out.push_back(i);
            }
        }
        return out;
    }
    int DispelInstances(const std::vector<EffectInstance>& list) override
    {
        calls.push_back("DispelInstances");
        int n = 0;
        std::erase_if(effects, [&](const FakeEffect& e) {
            const bool hit = std::ranges::any_of(list, [&](const EffectInstance& i) { return i.token != 0 && i.token == e.inst.token; });
            n += hit;
            return hit;
        });
        return n;
    }
    int DispelAllFrom(const FormRef& src) override
    {
        calls.push_back("DispelAllFrom " + src.Key());
        const auto before = effects.size();
        std::erase_if(effects, [&](const FakeEffect& e) { return e.inst.source == src && e.target == 0; });
        return static_cast<int>(before - effects.size());
    }
    ActionResult RemoveSpell(const FormRef& f) override
    {
        calls.push_back("RemoveSpell " + f.Key());
        known[f.Key()] = false;
        return ActionResult::Ok();
    }

    std::vector<OutfitPiece> GetWorn() override { return worn; }
    bool HasPiece(const OutfitPiece& p) override { return ItemCount(p.form) > 0; }
    ActionResult EquipPiece(const OutfitPiece& p) override
    {
        calls.push_back("EquipPiece " + p.form.Key());
        if (p.kind == PieceKind::Armor) {
            std::erase_if(worn, [&](const OutfitPiece& w) { return w.kind == PieceKind::Armor && (w.slotMask & p.slotMask); });
        } else {
            std::erase_if(worn, [&](const OutfitPiece& w) { return w.kind == p.kind; });
        }
        worn.push_back(p);
        return ActionResult::Ok();
    }
    ActionResult UnequipArmorSlots(std::uint32_t mask) override
    {
        calls.push_back(std::format("UnequipArmorSlots {:#x}", mask));
        std::erase_if(worn, [&](const OutfitPiece& w) { return w.kind == PieceKind::Armor && (w.slotMask & mask); });
        return ActionResult::Ok();
    }

    std::vector<FollowerInfo> GetFollowers(float range) override
    {
        std::vector<FollowerInfo> out;
        for (const auto& f : followers) {
            if (f.distance <= range) out.push_back(f);
        }
        return out;
    }

    bool KnowsAnyWordOfPower() override { return wordOfPower; }
    bool HasReadBook(const FormRef& b) override { return std::ranges::find(booksRead, b) != booksRead.end(); }
    void Notify(const std::string& text) override { notes.push_back(text); }
};

}  // namespace tvk::test
