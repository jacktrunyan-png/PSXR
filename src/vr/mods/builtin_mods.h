// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// PSXR: a game with code of its own in the core (pcsx2/VR/GameDriver.h) has its switches on the Mods tab, beside the
// catalogue's mods: always there, never installed or removed, each one setting of the game's section of the ini.

#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "vr/mods/catalog.h"

namespace PSXR::VR::Mods::Builtin {

/// Every game's, in the order the tab shows them. `notes` is the line under the name.
const std::vector<Catalog::Mod>& All();
/// One of All's ids.
bool Is(std::string_view id);
/// As it is until the player touches it.
bool OnAtFirst(std::string_view id);

} // namespace PSXR::VR::Mods::Builtin
