// SPDX-License-Identifier: MIT
// Dev-only automated in-game tests. With settings.dev.testMode on, the plugin builds or loads
// a fixture save at the main menu, runs a tests/game/*.json script, checks game state through
// the adapter, writes TinvaakTestReport.json to the SKSE log folder, and quits the game.
#pragma once

#include <string>

#include "core/exec/executor.h"
#include "core/match/matcher.h"

namespace tvk::plugin {

class TestMode {
public:
    static TestMode& Get();

    void OnMainMenu();
    void OnGameLoaded();
    void Tick();
    void OnCommandResult(const Command& command, const ExecResult& result);
    [[nodiscard]] bool Active() const noexcept;

private:
    TestMode() = default;
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace tvk::plugin
