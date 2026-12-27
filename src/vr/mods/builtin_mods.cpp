// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vr/mods/builtin_mods.h"

#include <algorithm>

namespace PSXR::VR::Mods::Builtin {

namespace {

constexpr std::string_view kPrefix = "psxr-";

struct Switch {
    const char* key; ///< of the section, "1" on and "0" off
    const char* name;
    const char* line;
    bool on;
};

// Grand Theft Auto: Vice City (pcsx2/VR/games/ViceCity.cpp reads them).
constexpr Switch kViceCity[] = {
    {"sixty", "60 Pictures a Second", "Smoother; a crowded street may stutter. Off: the game's own 30", false},
    {"melee", "Punch and Swing for Real", "Your fists and what you hold hit what they touch", true},
    {"throwing", "Throw by Hand", "Hold the trigger, swing, let go", true},
    {"holsters", "Holsters on Your Body", "Grip at your hips, belt or over a shoulder", true},
    {"new_guns", "New Guns and Hands", "Hands that hold and pull triggers. Off: the game's own", true},
    {"two_hands", "Two-Handed Guns", "Left grip at the barrel holds a long gun; steadier aim", true},
    {"pump_action", "Pump the Shotgun", "In both hands: slide the pump for the next shot. Off: by itself", true},
    {"scope", "Rifle Scope", "Bring the rifle to your eye; the stick zooms", true},
    {"aim_dot", "Dot on Your Target", "A red light on whoever you'd hit", true},
    {"car_interior", "80s Car Interior", "A dash with a stereo, dials that work and a round wheel", true},
    {"guns", "A Set of Guns", "A bat, five guns and grenades from the start, refilled when empty", false},
    {"easy_aim", "Easier Aiming", "Hits people further from where you point", false},
    {"drive_by", "Shoot From the Car", "Grip away from the wheel to draw", true},
    {"hand_steering", "Hands on the Wheel", "Grip the wheel and turn it", true},
    {"bike_lean", "Lean to Steer a Bike", "Move your head to the side", true},
    {"touch_radio", "Touch the Radio", "Reach to the middle of the dashboard", true},
    {"arms", "Arms Follow Your Hands", "Off: the game's own arm movements", true},
    {"body", "See Your Body", "", true},
    {"snap_turn", "Turn in Steps", "Instead of smoothly", false},
    {"comfort_view", "Narrower View While Turning", "Against dizziness", false},
    {"watch_display", "Display on Your Wrist", "The map and health only while you look at your left wrist", false},
    {"glare", "Sun Glare", "The rings of light across the lens", false},
    {"trails", "Motion Trails", "The original game's blur", false},
    {"first_person_scenes", "Cutscenes as Tommy", "From his head while he's in the picture", true},
    {"island_stop", "Stop Between the Islands", "The original loading picture; from the next start", false},
};

std::vector<Catalog::Mod> Make() {
    std::vector<Catalog::Mod> out;
    for (const Switch& s : kViceCity) {
        Catalog::Mod m;
        m.id = std::string(kPrefix) + "vicecity-" + s.key;
        m.console = "ps2";
        m.kind = Catalog::Kind::Settings;
        m.category = "vr";
        m.name = s.name;
        m.notes = s.line;
        m.title = "Grand Theft Auto: Vice City";
        m.serials = {"SLUS-20552"};
        m.settings = {{"pcsx2", "ViceCity", s.key, "1"}};
        out.push_back(std::move(m));
    }
    return out;
}

} // namespace

const std::vector<Catalog::Mod>& All() {
    static const std::vector<Catalog::Mod> all = Make();
    return all;
}

bool Is(std::string_view id) {
    return id.substr(0, kPrefix.size()) == kPrefix;
}

bool OnAtFirst(std::string_view id) {
    const std::vector<Catalog::Mod>& all = All();
    for (std::size_t i = 0; i < all.size(); i++) {
        if (all[i].id == id) {
            return kViceCity[i].on;
        }
    }
    return false;
}

} // namespace PSXR::VR::Mods::Builtin
