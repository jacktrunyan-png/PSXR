// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The headset's controllers as they are now, for a core whose game is driven by the hands themselves
// (PSXR_GET_HANDS), and the shakes it asks for (PSXR_SET_BUZZ). No dependencies.

#pragma once

#include <algorithm>
#include <cstdint>
#include <mutex>

namespace PSXR::VR::HandsNow {

struct Hand {
    bool active = false;
    float position[3] = {}; ///< metres, in the space of the eyes' poses
    float orientation[4] = {0.0f, 0.0f, 0.0f, 1.0f}; ///< the aim pose: it points along -Z
    float trigger = 0.0f, grip = 0.0f;
    float stick[2] = {};
    bool stick_click = false;
};

struct Hands {
    bool valid = false; ///< the controllers are the game's (no menu of PSXR's is open, the session has the focus)
    Hand hand[2];       ///< left, right
    uint32_t buttons = 0; ///< A 1, B 2, X 4, Y 8, Menu 16
};

struct Box {
    std::mutex mutex;
    Hands now;
    float buzz[2][2] = {}; ///< strength, seconds
};
inline Box g_box;

/// The XR thread, once a frame.
inline void Publish(const Hands& hands) {
    std::scoped_lock lock{g_box.mutex};
    g_box.now = hands;
}

inline Hands Now() {
    std::scoped_lock lock{g_box.mutex};
    return g_box.now;
}

inline void Buzz(int hand, float strength, float seconds) {
    if (hand < 0 || hand > 1 || !(strength > 0.0f)) {
        return;
    }
    std::scoped_lock lock{g_box.mutex};
    g_box.buzz[hand][0] = std::max(g_box.buzz[hand][0], std::min(strength, 1.0f));
    g_box.buzz[hand][1] = std::max(g_box.buzz[hand][1], std::clamp(seconds, 0.0f, 1.0f));
}

/// The XR thread: a shake asked for since the last call.
inline bool TakeBuzz(int hand, float* strength, float* seconds) {
    std::scoped_lock lock{g_box.mutex};
    float* b = g_box.buzz[hand];
    if (!(b[0] > 0.0f)) {
        return false;
    }
    *strength = b[0];
    *seconds = b[1];
    b[0] = b[1] = 0.0f;
    return true;
}

} // namespace PSXR::VR::HandsNow
