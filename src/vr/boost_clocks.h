// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// PSXR: the headset's short CPU boost (XR_PERF_SETTINGS_LEVEL_BOOST_EXT; on a Quest 3 and 3S 2.36 GHz for 1.92) while a
// game falls behind. The Quest allows it for less than 45 seconds on end and a fifth of the time, so it is asked for when
// the game is late and let go soon after. For ESPN NFL 2K5: smooth in a play, late in the views between plays.
#pragma once

#include <atomic>

namespace PSXR::VR {

class BoostClocks {
public:
    static constexpr int kLateCalls = 5;       ///< this many frames late in a row is a slow stretch, not a hitch
    static constexpr double kHold = 5.0;       ///< seconds it stays on after the last slow stretch noted
    static constexpr double kLongest = 40.0;   ///< seconds on end
    static constexpr double kRest = 3.0;       ///< seconds off after that

    /// The game's thread, each frame it paces: how late it is, in frames.
    void NoteFrame(double late_frames) {
        late = late_frames > 0.25 ? late + 1 : 0;
        if (late >= kLateCalls)
            behind.store(true, std::memory_order_relaxed);
    }

    /// The XR thread, each frame; `now` in seconds. Whether the boost should be on.
    bool Update(double now) {
        if (behind.exchange(false, std::memory_order_relaxed))
            last_behind = now;
        if (on) {
            if (now - since >= kLongest) {
                on = false;
                rest_until = now + kRest;
            } else if (now - last_behind >= kHold) {
                on = false;
            }
        } else if (now - last_behind < 0.5 && now >= rest_until) {
            on = true;
            since = now;
        }
        return on;
    }

private:
    int late = 0; // the game's thread
    std::atomic<bool> behind{false};
    double last_behind = -1000.0, since = 0.0, rest_until = -1000.0; // the XR thread
    bool on = false;
};

inline BoostClocks g_boost_clocks;

} // namespace PSXR::VR
