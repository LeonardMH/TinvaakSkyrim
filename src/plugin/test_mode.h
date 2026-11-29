// SPDX-License-Identifier: MIT
// Dev-only automated in-game tests (spike S8). Active only when the test runner has written
// <SKSE log dir>/Tinvaak/testrun.json. At the main menu it builds (or loads) a fixture save,
// runs each tests/game/*.json script, checks game state, writes TinvaakTestReport.json to the
// SKSE log folder and quits the game.
#pragma once

#include <memory>
#include <string>

#include "core/exec/executor.h"
#include "core/match/matcher.h"

namespace tvk::plugin {

class TestMode {
public:
    static TestMode& Get();
    ~TestMode();

    void OnMainMenu();
    void OnGameLoaded();
    void Tick();
    void OnCommandResult(const Command& command, const ExecResult& result);
    void OnSpellCast(RE::FormID spell);
    [[nodiscard]] bool Active() const noexcept;

    // Runs a console command (test fixture only).
    static void Console(const std::string& command, RE::TESObjectREFR* target = nullptr);

private:
    TestMode() = default;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace tvk::plugin
