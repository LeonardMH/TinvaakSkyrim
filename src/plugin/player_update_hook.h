// SPDX-License-Identifier: MIT
// The plugin's one engine hook: PlayerCharacter::Update, through its vtable (SE/AE slot 0xAD,
// VR 0xAF). Fed button events reach the shout handler only from here; from an SKSE task (a job
// thread on 1.6.1170) it takes them and never shouts (spike S3).
#pragma once

#include <functional>

namespace tvk::plugin {

// Calls onUpdate(delta) after each player update. Returns false if the hook could not be written.
bool InstallPlayerUpdateHook(void (*onUpdate)(float delta));
[[nodiscard]] bool PlayerUpdateHookInstalled() noexcept;
// Runs fn after the next player update (now, through the caller, if the hook isn't installed).
// For engine work that crashed from an SKSE task, such as moving an actor between cells.
void RunOnPlayerUpdate(std::function<void()> fn);

}  // namespace tvk::plugin
