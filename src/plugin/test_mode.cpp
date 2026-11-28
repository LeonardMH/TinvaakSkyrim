// SPDX-License-Identifier: MIT
#include "pch.h"

#include "plugin/test_mode.h"

namespace tvk::plugin {

TestMode& TestMode::Get()
{
    static TestMode t;
    return t;
}

void TestMode::OnMainMenu() {}
void TestMode::OnGameLoaded() {}
void TestMode::Tick() {}
void TestMode::OnCommandResult(const Command&, const ExecResult&) {}
bool TestMode::Active() const noexcept { return false; }

}  // namespace tvk::plugin
