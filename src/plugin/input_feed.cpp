// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/input_feed.h"

namespace tvk::plugin {

namespace {

struct Route {
    RE::PlayerInputHandler* handler = nullptr;
    RE::BSFixedString userEvent;
    RE::INPUT_DEVICE device = RE::INPUT_DEVICE::kKeyboard;
    std::uint32_t idCode = 0;
};

Route RouteFor(Control c)
{
    Route r;
    auto* pc = RE::PlayerControls::GetSingleton();
    auto* events = RE::UserEvents::GetSingleton();
    auto* map = RE::ControlMap::GetSingleton();
    if (!pc || !events) return r;
    switch (c) {
    case Control::Shout:
        r.handler = pc->shoutHandler;
        r.userEvent = events->shout;
        r.device = RE::INPUT_DEVICE::kKeyboard;
        break;
    case Control::RightAttack:
        r.handler = pc->attackBlockHandler;
        r.userEvent = events->rightAttack;
        r.device = RE::INPUT_DEVICE::kMouse;
        break;
    case Control::LeftAttack:
        r.handler = pc->attackBlockHandler;
        r.userEvent = events->leftAttack;
        r.device = RE::INPUT_DEVICE::kMouse;
        break;
    }
    if (map) {
        auto key = map->GetMappedKey(r.userEvent.c_str(), r.device);
        if (key == 0xFF) {
            r.device = RE::INPUT_DEVICE::kKeyboard;
            key = map->GetMappedKey(r.userEvent.c_str(), r.device);
        }
        r.idCode = key == 0xFF ? 0 : key;
    }
    return r;
}

}  // namespace

InputFeed::~InputFeed()
{
    std::lock_guard lock(mutex_);
    for (auto& p : presses_) {
        if (p.event) RE::free(p.event);
    }
}

bool InputFeed::Active() const
{
    std::lock_guard lock(mutex_);
    return !presses_.empty();
}

bool InputFeed::Holding(Control c) const
{
    std::lock_guard lock(mutex_);
    for (const auto& p : presses_) {
        if (p.control == c && !p.releaseNow) return true;
    }
    return false;
}

void InputFeed::Press(Control c, float holdSec)
{
    std::lock_guard lock(mutex_);
    for (auto& old : presses_) {
        if (old.control == c) old.releaseNow = true;
    }
    PressState p;
    p.control = c;
    p.hold = holdSec;
    presses_.push_back(p);
}

void InputFeed::Release(Control c)
{
    std::lock_guard lock(mutex_);
    for (auto& p : presses_) {
        if (p.control == c) p.releaseNow = true;
    }
}

void InputFeed::ReleaseAll()
{
    std::lock_guard lock(mutex_);
    for (auto& p : presses_) p.releaseNow = true;
}

bool InputFeed::Send(PressState& p, float value, float heldSecs)
{
    const auto route = RouteFor(p.control);
    auto* pc = RE::PlayerControls::GetSingleton();
    if (!route.handler || !pc) {
        logs::warn("input feed: no handler for control {}", static_cast<int>(p.control));
        return false;
    }
    if (!p.event) {
        p.event = RE::ButtonEvent::Create(route.device, route.userEvent, route.idCode, value, heldSecs);
        if (!p.event) return false;
    } else {
        p.event->GetRuntimeData().value = value;
        p.event->GetRuntimeData().heldDownSecs = heldSecs;
    }
    const bool enabled = route.handler->IsInputEventHandlingEnabled();
    if (!enabled || !route.handler->CanProcess(p.event)) {
        if (!p.loggedRefusal) {
            logs::info("input feed: control {} refused ({}; key {:#x}, value {})", static_cast<int>(p.control),
                       enabled ? "CanProcess false" : "handling disabled", route.idCode, value);
            p.loggedRefusal = true;
        }
        return false;
    }
    if (!p.loggedAccepted) {
        logs::info("input feed: control {} accepted (key {:#x}, value {})", static_cast<int>(p.control), route.idCode, value);
        p.loggedAccepted = true;
    }
    route.handler->ProcessButton(p.event, &pc->data);
    return true;
}

void InputFeed::Tick(float dt)
{
    std::lock_guard lock(mutex_);
    for (auto& p : presses_) {
        if (!p.down) {
            Send(p, 1.0f, 0.0f);  // button down
            p.down = true;
            continue;
        }
        p.held += dt;
        const bool timeUp = p.hold >= 0.0f && p.held >= p.hold;
        if (timeUp || p.releaseNow) {
            Send(p, 0.0f, std::max(p.held, 0.01f));  // button up
            p.releaseNow = true;
            p.hold = -2.0f;  // marks finished
        } else {
            Send(p, 1.0f, p.held);  // held
        }
    }
    std::erase_if(presses_, [](PressState& p) {
        const bool done = p.hold == -2.0f;
        if (done && p.event) {
            RE::free(p.event);
            p.event = nullptr;
        }
        return done;
    });
}

}  // namespace tvk::plugin
