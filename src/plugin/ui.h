// SPDX-License-Identifier: MIT
#pragma once

#include <string>

namespace tvk::plugin::Ui {

// Registers the "Tinvaak" section of SKSE Menu Framework (flat only; VR uses defaults and files).
void Register();

// UI string table (Data/SKSE/Plugins/Tinvaak/lang/en.json); falls back to the English text.
[[nodiscard]] const char* T(const char* english);

}  // namespace tvk::plugin::Ui
