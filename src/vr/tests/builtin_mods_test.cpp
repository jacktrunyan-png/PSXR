// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Each switch is a setting its game's code really reads, with the same value to begin with.

#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include "vr/mods/builtin_mods.h"

using namespace PSXR::VR::Mods;

int main(int argc, char** argv) {
    int failures = 0;
    const auto check = [&failures](bool ok, const std::string& what) {
        if (!ok) {
            std::printf("failed: %s\n", what.c_str());
            failures++;
        }
    };
    check(argc > 1, "the games' folder as the argument");
    std::ifstream in(std::string(argc > 1 ? argv[1] : ".") + "/ViceCity.cpp");
    const std::string code{std::istreambuf_iterator<char>(in), {}};
    check(!code.empty(), "ViceCity.cpp read");
    std::set<std::string> ids;
    for (const Catalog::Mod& m : Builtin::All()) {
        check(Builtin::Is(m.id) && ids.insert(m.id).second, m.id + ": an id of its own");
        check(m.settings.size() == 1 && m.settings[0].emulator == "pcsx2" && m.settings[0].value == "1",
              m.id + ": one setting");
        check(m.ServesSerial("SLUS-20552") && !m.name.empty(), m.id + ": its game and its name");
        if (m.settings.size() == 1) {
            const bool on = Builtin::OnAtFirst(m.id);
            const std::string key = "\"" + m.settings[0].key + "\", ";
            check(code.find(key + (on ? "1)" : "0)")) != std::string::npos ||
                      code.find(key + (on ? "true)" : "false)")) != std::string::npos,
                  "the game's code reads " + key + (on ? "on" : "off") + " at first");
        }
    }
    check(!ids.empty(), "there are switches");
    check(!Builtin::Is("somebody-elses") && !Builtin::OnAtFirst("somebody-elses"), "the catalogue's are not");
    std::printf("%zu switches, %d failures\n", ids.size(), failures);
    return failures != 0;
}
