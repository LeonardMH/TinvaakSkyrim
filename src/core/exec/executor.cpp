// SPDX-License-Identifier: MIT
#include "core/exec/executor.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/exec/potion_choice.h"
#include "core/outfit/wear.h"

namespace tvk {

namespace {

constexpr std::size_t kMaxPreviousOutfits = 10;
constexpr double kEventEchoSec = 2.0;

std::string HandText(Hand h)
{
    switch (h) {
    case Hand::Left: return "left hand";
    case Hand::Right: return "right hand";
    case Hand::Both: return "both hands";
    }
    return "right hand";
}

std::string Join(const std::vector<std::string>& parts, std::string_view sep)
{
    std::string out;
    for (const auto& p : parts) {
        if (!out.empty()) out += sep;
        out += p;
    }
    return out;
}

}  // namespace

std::string TitleCase(std::string s)
{
    bool start = true;
    for (auto& c : s) {
        if (start && c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
        start = c == ' ';
    }
    return s;
}

Executor::Executor(IGameAdapter& game, const Settings& settings, CharacterData& data) :
    game_(game), settings_(settings), data_(data), runner_(game, *this, data.ledger), maintainer_(game, settings, data.maintained)
{
    maintainer_.onNote = [this](const std::string& note) {
        if (onNote) onNote(note);
    };
    runner_.onFinished = [this](const RecitalRunner::Report& r) {
        if (!onNote) return;
        std::string note = std::format("{}: {} step{}", r.recitalName, r.ran, r.ran == 1 ? "" : "s");
        if (!r.skipped.empty()) note += std::format(", {} skipped", r.skipped.size());
        if (!r.failed.empty()) note += std::format(", {} failed", r.failed.size());
        if (r.ended != "done") note += " (" + r.ended + ")";
        onNote(note);
    };
}

// ---------------------------------------------------------------- helpers

std::optional<std::string> Executor::LockedReason()
{
    const auto& lore = settings_.lore;
    if (!lore.enabled) {
        return std::nullopt;
    }
    if (lore.wordOfPower && game_.KnowsAnyWordOfPower()) {
        return std::nullopt;
    }
    for (const auto& book : lore.books) {
        if (game_.HasReadBook(book)) {
            return std::nullopt;
        }
    }
    if (lore.wordOfPower && lore.books.empty()) return "Your voice is not yet awake: learn a Word of Power";
    if (!lore.wordOfPower) return "Your voice is not yet awake: read the chosen book";
    return "Your voice is not yet awake: learn a Word of Power or read the chosen book";
}

std::optional<std::string> Executor::CooldownReason()
{
    const double cd = settings_.balance.cooldownSec;
    if (cd <= 0.0) {
        return std::nullopt;
    }
    const double left = lastVoiceCast_ + cd - game_.Now();
    if (left > 0.0) {
        return std::format("Voice cast ready in {:.0f} s", std::ceil(left));
    }
    return std::nullopt;
}

void Executor::MarkVoiceCast() { lastVoiceCast_ = game_.Now(); }

Hand Executor::ChooseSpellHand(const FormRef& spell, bool twoHanded, std::optional<Hand> asked)
{
    if (twoHanded) return Hand::Both;
    if (asked) return *asked;
    switch (settings_.equipStyle) {
    case EquipStyle::AlwaysRight: return Hand::Right;
    case EquipStyle::AlwaysLeft: return Hand::Left;
    case EquipStyle::Vanilla:
        // Like the favorites hotkey: right hand first; said again while it's in the right hand, the left.
        return game_.IsEquipped(spell, Hand::Right) ? Hand::Left : Hand::Right;
    }
    return Hand::Right;
}

Hand Executor::ChooseItemHand(const VocabEntry& item, std::optional<Hand> asked)
{
    if (item.kind == EntryKind::Shield || item.kind == EntryKind::Torch) return Hand::Left;
    if (item.twoHanded || item.kind == EntryKind::Ammo || item.kind == EntryKind::Armor) return Hand::Right;
    if (asked) return *asked;
    switch (settings_.equipStyle) {
    case EquipStyle::AlwaysRight: return Hand::Right;
    case EquipStyle::AlwaysLeft: return Hand::Left;
    case EquipStyle::Vanilla:
        if (game_.IsEquipped(item.form, Hand::Right) && game_.ItemCount(item.form) >= 2) return Hand::Left;
        return Hand::Right;
    }
    return Hand::Right;
}

void Executor::RecordStep(RecitalStep step)
{
    if (!recorder_.Active()) {
        return;
    }
    if (recorder_.Record(step, game_.Now()) && onNote) {
        onNote(std::format("Recording: {} step{}", recorder_.Count(), recorder_.Count() == 1 ? "" : "s"));
    }
    lastRecordedForm_ = step.form;
    lastRecordedAt_ = game_.Now();
}

Recital* Executor::FindRecital(const std::string& key)
{
    const std::string id = key.starts_with("recital:") ? key.substr(8) : key;
    for (auto& r : data_.recitals) {
        if (r.id == id) return &r;
    }
    return nullptr;
}

Outfit* Executor::FindOutfitById(const std::string& id)
{
    for (auto& o : data_.outfits) {
        if (o.id == id) return &o;
    }
    return nullptr;
}

Outfit* Executor::FindOutfitByKey(const std::string& key)
{
    return FindOutfitById(key.starts_with("outfit:") ? key.substr(7) : key);
}

// ---------------------------------------------------------------- dispatch

ExecResult Executor::Execute(const Command& c)
{
    if (c.kind == CommandKind::Pause) {
        paused_ = true;
        return Ok("Listening paused");
    }
    if (c.kind == CommandKind::Resume) {
        paused_ = false;
        return Ok("Listening");
    }
    if (auto locked = LockedReason()) {
        return Fail(*locked);
    }
    const auto status = game_.GetStatus();
    if (status.dead) {
        return Fail("");
    }

    switch (c.kind) {
    case CommandKind::EquipSpell: return EquipSpell(c);
    case CommandKind::CastSpell: return CastSpell(c);
    case CommandKind::CastOnFollower: return CastOnFollower(c);
    case CommandKind::HoldSpell: return HoldSpell(c);
    case CommandKind::MaintainSpell: return MaintainSpell(c);
    case CommandKind::Release: {
        if (!game_.IsConcentrating()) return Fail("Nothing to release");
        auto r = game_.StopConcentration();
        return r.ok ? Ok("Released") : Fail(r.message);
    }
    case CommandKind::Shout: return Shout(c);
    case CommandKind::EquipShout:
    case CommandKind::EquipPower: {
        auto r = game_.EquipVoice(c.target->form);
        return r.ok ? Ok(c.target->display) : Fail(r.message);
    }
    case CommandKind::UsePower: {
        if (auto cd = CooldownReason()) return Fail(*cd);
        auto r = game_.UsePower(c.target->form);
        if (!r.ok) return Fail(r.message);
        MarkVoiceCast();
        RecordStep({ StepKind::Cast, c.target->form, {}, 0.0f, UndoMethod::Dispel, c.target->display });
        return Ok(c.target->display);
    }
    case CommandKind::EquipItem: return EquipItem(c);
    case CommandKind::UnequipItem: {
        auto r = game_.UnequipItem(c.target->form);
        return r.ok ? Ok("Unequipped " + c.target->display) : Fail(r.message);
    }
    case CommandKind::Torch: {
        auto r = game_.EquipTorch();
        return r.ok ? Ok("Torch") : Fail(r.message);
    }
    case CommandKind::EquipScroll: {
        const Hand h = c.hand.value_or(Hand::Right);
        auto r = game_.EquipItem(c.target->form, h, {});
        return r.ok ? Ok(std::format("{}, {}", c.target->display, HandText(h))) : Fail(r.message);
    }
    case CommandKind::CastScroll: {
        if (auto cd = CooldownReason()) return Fail(*cd);
        auto r = game_.UseScroll(c.target->form, c.hand.value_or(Hand::Right));
        if (!r.ok) return Fail(r.message);
        MarkVoiceCast();
        return Ok("Read " + c.target->display);
    }
    case CommandKind::DrinkPotion:
    case CommandKind::Eat: {
        auto r = game_.Consume(c.target->form);
        if (!r.ok) return Fail(r.message);
        RecordStep({ StepKind::Consume, c.target->form, {}, 0.0f, UndoMethod::Dispel, c.target->display });
        return Ok((c.kind == CommandKind::Eat ? "Ate " : "Drank ") + c.target->display);
    }
    case CommandKind::DrinkEffect: return DrinkEffect(c);
    case CommandKind::ApplyPoison: {
        const Hand h = c.hand.value_or(Hand::Right);
        auto r = game_.ApplyPoison(c.target->form, h);
        return r.ok ? Ok(std::format("{} on {} weapon", c.target->display, h == Hand::Left ? "left" : "right")) : Fail(r.message);
    }
    case CommandKind::WearOutfit: {
        auto* o = FindOutfitByKey(c.target->key);
        if (!o) return Fail("Outfit not found");
        return WearOutfit(*o);
    }
    case CommandKind::PreviousOutfit: {
        if (data_.previousOutfits.empty()) return Fail("No previous outfit");
        Outfit prev;
        prev.name = "Previous outfit";
        prev.pieces = data_.previousOutfits.front();
        prev.removeOthers = true;
        data_.previousOutfits.pop_front();
        const auto worn = game_.GetWorn();
        const auto plan = outfit::PlanWear(prev, worn);
        if (plan.unequipMask) game_.UnequipArmorSlots(plan.unequipMask);
        int missing = 0;
        for (const auto& p : plan.equipOrder) {
            if (!game_.HasPiece(p) || !game_.EquipPiece(p).ok) ++missing;
        }
        return Ok(missing ? std::format("Previous outfit ({} missing)", missing) : "Previous outfit");
    }
    case CommandKind::SaveOutfit: return SaveOutfit(c);
    case CommandKind::ClearHands: {
        auto r = game_.ClearHands();
        return r.ok ? Ok("Hands cleared") : Fail(r.message);
    }
    case CommandKind::RunRecital: {
        auto* r = FindRecital(c.target->key);
        if (!r) return Fail("Recital not found");
        return RunRecital(*r);
    }
    case CommandKind::Halt:
        if (!runner_.Running()) return Fail("No recital running");
        runner_.Halt();
        return Ok("Halting");
    case CommandKind::EndRecital: {
        auto* r = FindRecital(c.target->key);
        if (!r) return Fail("Recital not found");
        return EndRecital(*r);
    }
    case CommandKind::EndSpell: {
        // Ending a maintained spell also stops keeping it up; otherwise it would come straight back.
        const bool wasMaintained = StopMaintaining(c.target->form);
        const int n = game_.DispelAllFrom(c.target->form);
        if (n > 0) return Ok("Ended " + c.target->display + (wasMaintained ? "; no longer maintained" : ""));
        if (wasMaintained) return Ok("No longer maintaining " + c.target->display);
        return Fail(c.target->display + " isn't active");
    }
    case CommandKind::BeginRecital:
        if (recorder_.Active()) return Fail("Already recording");
        recorder_.Begin(game_.Now());
        return Ok("Recording: 0 steps");
    case CommandKind::SealRecital: return SealRecital(c);
    case CommandKind::Pause:
    case CommandKind::Resume:
    case CommandKind::Count: break;
    }
    return Fail("Unknown command");
}

// ---------------------------------------------------------------- spells

ExecResult Executor::EquipSpell(const Command& c)
{
    auto info = game_.GetSpell(c.target->form);
    if (!info) return Fail(c.target->display + " not found");
    const Hand h = ChooseSpellHand(c.target->form, info->twoHanded || c.target->twoHanded, c.hand);
    ActionResult r;
    if (h == Hand::Both) {
        r = game_.EquipSpell(c.target->form, Hand::Right);
        if (r.ok) r = game_.EquipSpell(c.target->form, Hand::Left);
    } else {
        r = game_.EquipSpell(c.target->form, h);
    }
    return r.ok ? Ok(std::format("{}, {}", c.target->display, HandText(h))) : Fail(r.message);
}

ActionResult Executor::RunCast(const FormRef& spell, CastMode mode, float costMult)
{
    if (mode == CastMode::Native) {
        auto info = game_.GetSpell(spell);
        auto r = game_.CastNative(spell, Hand::Right);
        if (r.ok && info && std::abs(costMult - 1.0f) > 0.001f) {
            game_.AdjustMagicka(info->magickaCost * (costMult - 1.0f));
        }
        return r;
    }
    return game_.CastQuick(spell, Hand::Right, 0, costMult, settings_.balance.quickCastXp);
}

ExecResult Executor::CastSpell(const Command& c)
{
    if (auto cd = CooldownReason()) return Fail(*cd);
    auto info = game_.GetSpell(c.target->form);
    if (!info) return Fail(c.target->display + " not found");
    if (info->casting == CastingType::Concentration) {
        return HoldSpell(c);
    }
    const float mult = settings_.balance.voiceCostMult;
    const auto status = game_.GetStatus();
    const bool native = settings_.singleCastMode == CastMode::Native;
    // Both hands, cast natively: a dual cast with the perk, else one cast from each hand, as
    // pressing both buttons does. Quick casts, and two-handed spells, come from one hand.
    Hand h = c.hand.value_or(Hand::Right);
    if (h == Hand::Both && (!native || info->twoHanded)) h = Hand::Right;
    float cost = info->magickaCost;
    if (h == Hand::Both) cost = info->canDualCast ? info->dualCastCost : 2.0f * info->magickaCost;
    if (status.magicka + 0.01f < cost * mult) {
        return Fail("Not enough magicka");
    }
    ActionResult r;
    if (native) {
        r = game_.CastNative(c.target->form, h);
        if (r.ok && std::abs(mult - 1.0f) > 0.001f) {
            game_.AdjustMagicka(cost * (mult - 1.0f));
        }
    } else {
        r = game_.CastQuick(c.target->form, h, 0, mult, settings_.balance.quickCastXp);
    }
    if (!r.ok) return Fail(r.message);
    MarkVoiceCast();
    RecordStep({ StepKind::Cast, c.target->form, {}, 0.0f, DefaultUndo(StepKind::Cast, false), c.target->display });
    return Ok("Cast " + c.target->display);
}

ExecResult Executor::CastOnFollower(const Command& c)
{
    if (!c.follower) return Fail("No follower named");
    if (auto cd = CooldownReason()) return Fail(*cd);
    auto info = game_.GetSpell(c.target->form);
    if (!info) return Fail(c.target->display + " not found");
    if (info->delivery == Delivery::Self) {
        return Fail(info->name + " can only be cast on yourself");
    }
    if (info->hostile && !settings_.followers.allowHostile) {
        return Fail(std::format("{} would harm {}", info->name, c.follower->display));
    }
    const auto followers = game_.GetFollowers(settings_.followers.range);
    const auto it = std::ranges::find_if(followers, [&](const FollowerInfo& f) {
        return f.handle == c.follower->handle || (f.base == c.follower->form && c.follower->form.Valid());
    });
    if (it == followers.end()) {
        return Fail(c.follower->display + " is not nearby");
    }
    const float mult = settings_.balance.voiceCostMult;
    if (game_.GetStatus().magicka + 0.01f < info->magickaCost * mult) {
        return Fail("Not enough magicka");
    }
    // Follower casts always use a script cast with the follower as target, so nothing needs aiming.
    auto r = game_.CastQuick(c.target->form, Hand::Right, it->handle, mult, settings_.balance.quickCastXp);
    if (!r.ok) return Fail(r.message);
    MarkVoiceCast();
    return Ok(std::format("{} on {}", c.target->display, it->name));
}

ExecResult Executor::HoldSpell(const Command& c)
{
    auto info = game_.GetSpell(c.target->form);
    if (!info) return Fail(c.target->display + " not found");
    if (info->casting != CastingType::Concentration) {
        return Fail(info->name + " is not a concentration spell");
    }
    const Hand h = c.hand.value_or(Hand::Right);
    auto r = game_.StartConcentration(c.target->form, h);
    return r.ok ? Ok(std::format("Holding {}, {}", info->name, HandText(h))) : Fail(r.message);
}

ExecResult Executor::MaintainSpell(const Command& c)
{
    auto info = game_.GetSpell(c.target->form);
    if (!info) return Fail(c.target->display + " not found");
    if (auto why = MaintainRefusal(*info)) return Fail(*why);
    const Hand hand = c.hand.value_or(Hand::Both);
    auto it = std::ranges::find_if(data_.maintained, [&](const MaintainedSpell& m) { return m.spell == c.target->form; });
    const bool already = it != data_.maintained.end();
    if (!already) {
        data_.maintained.push_back({ c.target->form, info->name, hand });
    } else {
        it->hand = hand;
        it->name = info->name;
    }
    maintainer_.CheckSoon(c.target->form);
    const auto how = hand == Hand::Both ? "dual cast when it can" : HandText(hand);
    std::string note;
    if (!settings_.maintain.enabled) note = " (maintain is off in settings)";
    else if (!settings_.maintain.inCombat) note = ", out of combat";
    return Ok(std::format("{} {}, {}{}", already ? "Still maintaining" : "Maintaining", info->name, how, note));
}

bool Executor::StopMaintaining(const FormRef& spell)
{
    return std::erase_if(data_.maintained, [&](const MaintainedSpell& m) { return m.spell == spell; }) > 0;
}

ExecResult Executor::Shout(const Command& c)
{
    const int words = std::max(1, c.target->words);
    const int known = game_.ShoutWordsUnlocked(c.target->form);
    if (known <= 0) return Fail("You don't know " + c.target->display);
    if (known < words) {
        return Fail(std::format("You know {} word{} of {}", known, known == 1 ? "" : "s", c.target->display));
    }
    const auto status = game_.GetStatus();
    if (status.shoutCooldown > 0.05f) {
        return Fail(std::format("Your voice is recovering ({:.0f} s)", std::ceil(status.shoutCooldown)));
    }
    auto r = game_.FireShout(c.target->form, words);
    if (!r.ok) return Fail(r.message);
    RecordStep({ StepKind::Cast, c.target->form, {}, 0.0f, UndoMethod::None, c.target->display });
    return Ok(c.Describe());
}

// ---------------------------------------------------------------- items

ExecResult Executor::EquipItem(const Command& c)
{
    const auto& item = *c.target;
    if (item.kind == EntryKind::Torch) {
        auto r = game_.EquipTorch();
        return r.ok ? Ok(item.display) : Fail(r.message);
    }
    const Hand h = ChooseItemHand(item, c.hand);
    if (h == Hand::Both && !item.twoHanded) {
        if (game_.ItemCount(item.form) < 2) return Fail("Only one " + item.display);
        auto r = game_.EquipItem(item.form, Hand::Right, {});
        if (r.ok) r = game_.EquipItem(item.form, Hand::Left, {});
        return r.ok ? Ok(item.display + ", both hands") : Fail(r.message);
    }
    auto r = game_.EquipItem(item.form, h, {});
    if (!r.ok) return Fail(r.message);
    if (item.kind == EntryKind::Weapon && !item.twoHanded) {
        return Ok(std::format("{}, {}", item.display, HandText(h)));
    }
    return Ok(item.display);
}

ExecResult Executor::DrinkEffect(const Command& c)
{
    const std::string effectKey = c.target->key.starts_with("effect:") ? c.target->key.substr(7) : c.target->key;
    const auto potions = game_.GetPotions();
    float missing = 0.0f;
    for (const auto& p : potions) {
        if (const auto* e = FindEffect(p, effectKey); e && !e->actorValue.empty()) {
            missing = game_.ActorValueMissing(e->actorValue);
            break;
        }
    }
    const auto choice = ChoosePotion(potions, effectKey, settings_.potionPolicy, missing);
    if (!choice) return Fail("No potion of " + c.target->display);
    const auto& potion = potions[*choice];
    auto r = game_.Consume(potion.form);
    if (!r.ok) return Fail(r.message);
    RecordStep({ StepKind::Consume, potion.form, {}, 0.0f, UndoMethod::Dispel, potion.name });
    return Ok("Drank " + potion.name);
}

// ---------------------------------------------------------------- outfits

bool Executor::OutfitExists(const std::string& outfitId) { return FindOutfitById(outfitId) != nullptr; }

ActionResult Executor::RunConsume(const FormRef& item) { return game_.Consume(item); }

ActionResult Executor::RunOutfit(const std::string& outfitId)
{
    auto* o = FindOutfitById(outfitId);
    if (!o) return ActionResult::Fail("Outfit not found");
    auto r = WearOutfit(*o);
    return r.ok ? ActionResult::Ok(r.hud) : ActionResult::Fail(r.hud);
}

ExecResult Executor::WearOutfit(const Outfit& o)
{
    const auto worn = game_.GetWorn();
    data_.previousOutfits.push_front(worn);
    while (data_.previousOutfits.size() > kMaxPreviousOutfits) {
        data_.previousOutfits.pop_back();
    }
    const auto plan = outfit::PlanWear(o, worn);
    if (plan.unequipMask) {
        game_.UnequipArmorSlots(plan.unequipMask);
    }
    int missing = 0;
    for (const auto& piece : plan.equipOrder) {
        if (!game_.HasPiece(piece)) {
            ++missing;
            continue;
        }
        if (!game_.EquipPiece(piece).ok) {
            ++missing;
        }
    }
    RecordStep({ StepKind::Outfit, {}, o.id, 0.0f, UndoMethod::RestoreOutfit, o.name });
    if (missing) {
        return Ok(std::format("{} ({} piece{} missing)", o.name, missing, missing == 1 ? "" : "s"));
    }
    return Ok(o.name);
}

ExecResult Executor::SaveOutfit(const Command& c)
{
    const auto worn = game_.GetWorn();
    if (worn.empty()) return Fail("Nothing worn to save");
    std::string name = c.freeText.empty() ? std::string{} : TitleCase(c.freeText);
    if (name.empty()) {
        for (int n = 1;; ++n) {
            name = std::format("Outfit {}", n);
            if (std::ranges::none_of(data_.outfits, [&](const Outfit& o) { return IEquals(o.name, name); })) break;
        }
    }
    for (auto& o : data_.outfits) {
        if (IEquals(o.name, name)) {
            o.pieces = outfit::Capture(o.id, o.name, worn).pieces;
            return { true, "Saved outfit " + name, true };
        }
    }
    std::vector<std::string> ids;
    for (const auto& o : data_.outfits) ids.push_back(o.id);
    data_.outfits.push_back(outfit::Capture(NewId(ids), name, worn));
    return { true, std::format("Saved outfit {} ({} pieces)", name, worn.size()), true };
}

// ---------------------------------------------------------------- recitals

ExecResult Executor::RunRecital(const Recital& recital)
{
    const float mult = settings_.balance.voiceCostMult * settings_.balance.recitalCostMult;
    auto r = runner_.Start(recital, mult);
    return r.ok ? Ok(r.message) : Fail(r.message);
}

ExecResult Executor::SealRecital(const Command& c)
{
    if (!recorder_.Active()) return Fail("Not recording");
    if (recorder_.Count() == 0) {
        recorder_.Cancel();
        return Fail("Nothing recorded");
    }
    std::string name = c.freeText.empty() ? NextRecitalName(data_.recitals) : TitleCase(c.freeText);
    std::vector<std::string> ids;
    for (const auto& r : data_.recitals) ids.push_back(r.id);
    auto recital = recorder_.Seal(NewId(ids), name);
    recital.castMode = settings_.recitalCastMode;
    // Steps take their default undo from what they are.
    for (auto& s : recital.steps) {
        if (s.kind == StepKind::Cast) {
            auto info = game_.GetSpell(s.form);
            if (info && info->category == SpellCategory::Shout) {
                s.undo = UndoMethod::None;
            } else {
                s.undo = DefaultUndo(StepKind::Cast, info && info->category == SpellCategory::Ability);
            }
        }
    }
    const auto count = recital.steps.size();
    // Replace a recital of the same name.
    for (auto& existing : data_.recitals) {
        if (IEquals(existing.name, name)) {
            recital.id = existing.id;
            existing = std::move(recital);
            return { true, std::format("Sealed {} ({} steps)", name, count), true };
        }
    }
    data_.recitals.push_back(std::move(recital));
    return { true, std::format("Sealed {} ({} steps)", name, count), true };
}

ExecResult Executor::EndRecital(const Recital& recital)
{
    if (runner_.Running() && runner_.LastReport().recitalName == recital.name) {
        runner_.Halt();
    }
    std::vector<std::string> notes;
    int undone = 0;
    const auto* run = data_.ledger.Find(recital.id);
    if (run) {
        for (auto it = run->entries.rbegin(); it != run->entries.rend(); ++it) {
            const auto& e = *it;
            switch (e.undo) {
            case UndoMethod::Dispel: {
                int n = e.instances.empty() ? 0 : game_.DispelInstances(e.instances);
                if (n == 0) {
                    n = game_.DispelAllFrom(e.source);
                    if (n > 0) notes.push_back("fallback dispel");
                }
                undone += n > 0;
                break;
            }
            case UndoMethod::Recast:
                undone += game_.CastQuick(e.source, Hand::Right, 0, 1.0f, false).ok;
                break;
            case UndoMethod::RemoveSpell:
                undone += game_.RemoveSpell(e.source).ok;
                break;
            case UndoMethod::RestoreOutfit:
                if (!e.previousWorn.empty()) {
                    Outfit prev;
                    prev.pieces = e.previousWorn;
                    prev.removeOthers = true;
                    const auto plan = outfit::PlanWear(prev, game_.GetWorn());
                    if (plan.unequipMask) game_.UnequipArmorSlots(plan.unequipMask);
                    for (const auto& p : plan.equipOrder) {
                        if (game_.HasPiece(p)) game_.EquipPiece(p);
                    }
                    ++undone;
                }
                break;
            case UndoMethod::None: break;
            }
        }
        data_.ledger.Erase(recital.id);
    } else {
        // No record of a run: dispel by source and say so. Recast and outfit steps are left alone.
        notes.push_back("no run recorded, ended by source");
        for (const auto& s : recital.steps) {
            if (s.kind == StepKind::Outfit) continue;
            if (s.undo == UndoMethod::Dispel) undone += game_.DispelAllFrom(s.form) > 0;
            if (s.undo == UndoMethod::RemoveSpell) undone += game_.RemoveSpell(s.form).ok;
        }
    }
    if (undone == 0) {
        return Fail(recital.name + ": nothing to end");
    }
    std::string hud = "Ended " + recital.name;
    if (!notes.empty()) hud += " (" + Join(notes, ", ") + ")";
    return Ok(hud);
}

// ---------------------------------------------------------------- events and ticks

void Executor::OnPlayerCast(const FormRef& spell, const std::string& name)
{
    if (!recorder_.Active()) return;
    if (spell == lastRecordedForm_ && game_.Now() - lastRecordedAt_ < kEventEchoSec) return;
    auto info = game_.GetSpell(spell);
    UndoMethod undo = DefaultUndo(StepKind::Cast, info && info->category == SpellCategory::Ability);
    if (info && info->category == SpellCategory::Shout) undo = UndoMethod::None;
    RecordStep({ StepKind::Cast, spell, {}, 0.0f, undo, name });
}

void Executor::OnPlayerConsumed(const FormRef& item, const std::string& name)
{
    if (!recorder_.Active()) return;
    if (item == lastRecordedForm_ && game_.Now() - lastRecordedAt_ < kEventEchoSec) return;
    RecordStep({ StepKind::Consume, item, {}, 0.0f, UndoMethod::Dispel, name });
}

void Executor::Tick()
{
    runner_.Tick();
    std::string holdOff;
    if (runner_.Running()) holdOff = "a recital is running";
    else if (recorder_.Active()) holdOff = "recording a recital";
    maintainer_.Tick(holdOff);
    if (recorder_.TimedOut(game_.Now())) {
        recorder_.Cancel();
        if (onNote) onNote("Recording timed out");
    }
}

}  // namespace tvk
