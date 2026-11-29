// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/vocab_builder.h"

#include "plugin/util.h"

namespace tvk::plugin {

namespace {

constexpr std::uint32_t kShieldSlot = 1u << 9;

void Mix(std::uint64_t& h, std::uint64_t v)
{
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
}

void Mix(std::uint64_t& h, std::string_view s) { Mix(h, std::hash<std::string_view>{}(s)); }

template <class F>
void ForEachKnownSpell(RE::PlayerCharacter* p, F&& fn)
{
    std::set<RE::SpellItem*> seen;
    if (auto* list = BaseSpellList(p); list && list->spells) {
        for (std::uint32_t i = 0; i < list->numSpells; ++i) {
            if (list->spells[i] && seen.insert(list->spells[i]).second) fn(list->spells[i]);
        }
    }
    for (auto* s : p->GetActorRuntimeData().addedSpells) {
        if (s && seen.insert(s).second) fn(s);
    }
}

template <class F>
void ForEachKnownShout(RE::PlayerCharacter* p, F&& fn)
{
    auto* list = BaseSpellList(p);
    if (!list || !list->shouts) return;
    for (std::uint32_t i = 0; i < list->numShouts; ++i) {
        if (list->shouts[i]) fn(list->shouts[i]);
    }
}

bool TwoHanded(const RE::TESObjectWEAP* w)
{
    using T = RE::WEAPON_TYPE;
    const auto t = w->GetWeaponType();
    return t == T::kTwoHandSword || t == T::kTwoHandAxe || t == T::kBow || t == T::kCrossbow;
}

}  // namespace

std::shared_ptr<Vocabulary> BuildVocabulary(GameAdapter& game, const Settings& settings, const CharacterData& data,
                                            const AliasTable& aliases, std::uint32_t generation)
{
    auto vocab = std::make_shared<Vocabulary>();
    vocab->generation = generation;
    auto* p = Player();
    if (!p) {
        vocab->Finalize(aliases, settings.excluded);
        return vocab;
    }

    auto add = [&](EntryKind kind, RE::TESForm* form, std::string display) {
        VocabEntry e;
        e.kind = kind;
        e.form = ToRef(form);
        if (!e.form.Valid() || display.empty()) return static_cast<VocabEntry*>(nullptr);
        e.key = e.form.Key();
        e.display = std::move(display);
        vocab->Add(std::move(e));
        return &const_cast<VocabEntry&>(vocab->Entries().back());
    };

    // Spells and powers (abilities, diseases and unnamed forms are left out).
    ForEachKnownSpell(p, [&](RE::SpellItem* s) {
        const auto name = NameOf(s);
        if (name.empty()) return;
        using T = RE::MagicSystem::SpellType;
        switch (s->GetSpellType()) {
        case T::kSpell:
            if (auto* e = add(EntryKind::Spell, s, name)) {
                e->twoHanded = s->IsTwoHanded();
                e->concentration = s->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
            }
            break;
        case T::kPower:
        case T::kLesserPower:
        case T::kVoicePower: add(EntryKind::Power, s, name); break;
        default: break;
        }
    });

    // Shouts: the name equips; the unlocked words fire, said in Dovahzul or by what they mean in
    // English (the translation the game shows under each word: "force balance push"). English
    // forms give way to any other name that says the same ("fear" stays the Fear spell).
    ForEachKnownShout(p, [&](RE::TESShout* shout) {
        const auto name = NameOf(shout);
        if (name.empty()) return;
        add(EntryKind::Shout, shout, name);
        std::string words, english;
        bool englishOk = settings.shoutEnglishWords;
        for (int i = 0; i < 3; ++i) {
            auto* word = shout->variations[i].word;
            if (!word || !(word->GetFormFlags() & RE::TESForm::RecordFlags::kUnlocked)) break;
            const auto w = Vocabulary::DecodeDragonScript(NameOf(word));  // "D4" is "Dah"
            if (w.empty()) break;
            words += (words.empty() ? "" : " ") + w;
            const char* meaning = word->translation.c_str();
            if (!meaning || !*meaning) englishOk = false;
            if (englishOk) english += (english.empty() ? "" : " ") + std::string(meaning);
            VocabEntry e;
            e.kind = EntryKind::Dovahzul;
            e.form = ToRef(shout);
            e.key = e.form.Key() + "#" + std::to_string(i + 1);
            e.display = name;
            e.words = i + 1;
            e.extraForms = { words };
            if (englishOk) e.weakForms = { english };
            vocab->Add(std::move(e));
        }
    });

    // Carried items. Copies with custom names add their own spoken form.
    std::set<std::string> effects;
    auto inv = p->GetInventory();
    for (auto& [obj, data2] : inv) {
        auto& [count, entry] = data2;
        if (!obj || count <= 0) continue;
        std::string name = NameOf(obj);
        if (name.empty()) continue;
        std::vector<std::string> customNames;
        if (entry && entry->extraLists) {
            for (auto* xl : *entry->extraLists) {
                if (!xl) continue;
                if (const auto* t = xl->GetByType<RE::ExtraTextDisplayData>(); t && t->displayName.c_str() && *t->displayName.c_str()) {
                    customNames.emplace_back(t->displayName.c_str());
                }
            }
        }
        VocabEntry* e = nullptr;
        if (auto* w = obj->As<RE::TESObjectWEAP>()) {
            if ((e = add(EntryKind::Weapon, obj, name))) e->twoHanded = TwoHanded(w);
        } else if (auto* a = obj->As<RE::TESObjectARMO>()) {
            e = add((a->GetSlotMask().underlying() & kShieldSlot) ? EntryKind::Shield : EntryKind::Armor, obj, name);
        } else if (obj->Is(RE::FormType::Ammo)) {
            e = add(EntryKind::Ammo, obj, name);
        } else if (auto* l = obj->As<RE::TESObjectLIGH>(); l && l->CanBeCarried()) {
            e = add(EntryKind::Torch, obj, name);
        } else if (obj->Is(RE::FormType::Scroll)) {
            e = add(EntryKind::Scroll, obj, name);
        } else if (auto* alch = obj->As<RE::AlchemyItem>()) {
            if (alch->IsPoison()) {
                e = add(EntryKind::Poison, obj, name);
            } else if (alch->IsFood()) {
                e = add(EntryKind::Food, obj, name);
            } else {
                e = add(EntryKind::Potion, obj, name);
                for (const auto* eff : alch->effects) {
                    if (eff && eff->baseEffect) {
                        const auto key = ToRef(eff->baseEffect).Key();
                        const auto effName = NameOf(eff->baseEffect);
                        if (!effName.empty() && effects.insert(key).second) {
                            VocabEntry ve;
                            ve.kind = EntryKind::Effect;
                            ve.key = "effect:" + key;
                            ve.display = effName;
                            vocab->Add(std::move(ve));
                        }
                    }
                }
            }
        }
        if (e) {
            for (auto& c : customNames) {
                if (c != name) e->extraForms.push_back(c);
            }
        }
    }

    // This character's outfits and recitals.
    for (const auto& o : data.outfits) {
        VocabEntry e;
        e.kind = EntryKind::Outfit;
        e.key = "outfit:" + o.id;
        e.display = o.name;
        e.extraForms = o.aliases;
        vocab->Add(std::move(e));
    }
    for (const auto& r : data.recitals) {
        VocabEntry e;
        e.kind = EntryKind::Recital;
        e.key = "recital:" + r.id;
        e.display = r.name;
        e.extraForms = r.aliases;
        vocab->Add(std::move(e));
    }

    // Followers in range, only while one is loaded.
    for (const auto& f : game.GetFollowers(settings.followers.range)) {
        VocabEntry e;
        e.kind = EntryKind::Follower;
        e.form = f.base;
        e.key = "follower:" + f.base.Key();
        e.display = f.name;
        e.handle = f.handle;
        if (auto it = settings.followers.nicknames.find(e.key); it != settings.followers.nicknames.end()) {
            e.extraForms = it->second;
        }
        vocab->Add(std::move(e));
    }

    vocab->Finalize(aliases, settings.excluded);
    return vocab;
}

std::uint64_t VocabularySignature(GameAdapter& game, const Settings& settings, const CharacterData& data,
                                  const AliasTable& aliases)
{
    std::uint64_t h = 0;
    auto* p = Player();
    if (!p) return h;
    ForEachKnownSpell(p, [&](RE::SpellItem* s) { Mix(h, s->GetFormID()); });
    ForEachKnownShout(p, [&](RE::TESShout* s) {
        Mix(h, s->GetFormID());
        for (const auto& v : s->variations) Mix(h, v.word ? v.word->GetFormFlags() & 1u : 0u);
    });
    for (auto& [obj, count] : p->GetInventoryCounts()) {
        if (count > 0) Mix(h, (static_cast<std::uint64_t>(obj->GetFormID()) << 1) | 1u);
    }
    for (const auto& f : game.GetFollowers(settings.followers.range)) Mix(h, f.handle);
    for (const auto& o : data.outfits) Mix(h, o.name);
    for (const auto& r : data.recitals) Mix(h, r.name);
    Mix(h, settings.excluded.size());
    Mix(h, aliases.size());
    for (const auto& [k, v] : settings.followers.nicknames) Mix(h, k + std::to_string(v.size()));
    return h;
}

}  // namespace tvk::plugin
