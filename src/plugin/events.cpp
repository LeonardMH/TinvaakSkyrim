// SPDX-License-Identifier: MIT
// Game event sinks: menus, the player's container, spell casts, equips, and input buttons.
#include "pch.h"

#include "plugin/controller.h"
#include "plugin/events.h"

namespace tvk::plugin {

namespace {

class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (e) Controller::Get().OnMenu(e->menuName.c_str() ? e->menuName.c_str() : "", e->opening);
        return RE::BSEventNotifyControl::kContinue;
    }
};

class ContainerSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* e, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
    {
        constexpr RE::FormID kPlayer = 0x14;
        if (e && (e->oldContainer == kPlayer || e->newContainer == kPlayer)) Controller::Get().OnPlayerContainerChanged();
        return RE::BSEventNotifyControl::kContinue;
    }
};

class SpellCastSink final : public RE::BSTEventSink<RE::TESSpellCastEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* e, RE::BSTEventSource<RE::TESSpellCastEvent>*) override
    {
        if (e && e->object && e->object.get() == RE::PlayerCharacter::GetSingleton()) Controller::Get().OnPlayerSpellCast(e->spell);
        return RE::BSEventNotifyControl::kContinue;
    }
};

class EquipSink final : public RE::BSTEventSink<RE::TESEquipEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* e, RE::BSTEventSource<RE::TESEquipEvent>*) override
    {
        if (e && e->actor && e->actor.get() == RE::PlayerCharacter::GetSingleton()) Controller::Get().OnPlayerEquip(e->baseObject, e->equipped);
        return RE::BSEventNotifyControl::kContinue;
    }
};

class InputSink final : public RE::BSTEventSink<RE::InputEvent*> {
public:
    RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* events, RE::BSTEventSource<RE::InputEvent*>*) override
    {
        if (!events) return RE::BSEventNotifyControl::kContinue;
        for (auto* e = *events; e; e = e->next) {
            if (e->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) continue;
            auto* b = e->AsButtonEvent();
            if (!b) continue;
            if (b->IsDown()) Controller::Get().OnButton(e->GetDevice(), b->GetIDCode(), true);
            else if (b->IsUp()) Controller::Get().OnButton(e->GetDevice(), b->GetIDCode(), false);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

MenuSink g_menu;
ContainerSink g_container;
SpellCastSink g_cast;
EquipSink g_equip;
InputSink g_input;

}  // namespace

void RegisterEvents()
{
    if (auto* ui = RE::UI::GetSingleton()) {
        ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menu);
    }
    if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
        events->AddEventSink<RE::TESContainerChangedEvent>(&g_container);
        events->AddEventSink<RE::TESSpellCastEvent>(&g_cast);
        events->AddEventSink<RE::TESEquipEvent>(&g_equip);
    }
    if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
        input->AddEventSink(&g_input);
    }
    logs::info("event sinks registered");
}

}  // namespace tvk::plugin
