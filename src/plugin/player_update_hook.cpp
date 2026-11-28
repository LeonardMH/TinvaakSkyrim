// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/player_update_hook.h"

namespace tvk::plugin {

namespace {

using UpdateFn = void (*)(RE::PlayerCharacter*, float);

std::uintptr_t g_original = 0;
void (*g_onUpdate)(float) = nullptr;
std::mutex g_queueMutex;
std::vector<std::function<void()>> g_queue;

void UpdateThunk(RE::PlayerCharacter* player, float delta)
{
    reinterpret_cast<UpdateFn>(g_original)(player, delta);
    std::vector<std::function<void()>> queued;
    {
        std::lock_guard lock(g_queueMutex);
        queued.swap(g_queue);
    }
    try {
        if (g_onUpdate) g_onUpdate(delta);
        for (auto& fn : queued) fn();
    } catch (const std::exception& e) {
        logs::error("player update: {}", e.what());
    } catch (...) {
        logs::error("player update failed");
    }
}

}  // namespace

bool InstallPlayerUpdateHook(void (*onUpdate)(float delta))
{
    if (g_original) return true;
    g_onUpdate = onUpdate;
    REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_PlayerCharacter[0] };
    // Actor::Update: slot 0xAD on SE and AE, 0xAF on VR (CommonLib's Actor::Update).
    const std::size_t slot = REL::Module::IsVR() ? 0xAF : 0xAD;
    g_original = vtable.write_vfunc(slot, &UpdateThunk);
    if (!g_original) {
        logs::error("could not hook PlayerCharacter::Update");
        return false;
    }
    logs::info("hooked PlayerCharacter::Update (slot {:#x})", slot);
    return true;
}

bool PlayerUpdateHookInstalled() noexcept { return g_original != 0; }

void RunOnPlayerUpdate(std::function<void()> fn)
{
    if (!g_original) {
        fn();
        return;
    }
    std::lock_guard lock(g_queueMutex);
    g_queue.push_back(std::move(fn));
}

}  // namespace tvk::plugin
