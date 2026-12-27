// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// A game made for a DualShock 2 may steer by a curve of its own: nothing for the first part of the stick's way, then a
// power of the rest. On a stick with a longer, finer way all the steering then sits in a narrow band. This sends the
// stick that makes the game steer by a gentler curve instead (a profile's follow `steer`).

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>

namespace VR
{
	struct StickCurve
	{
		float dead = 0.0f; ///< the game's own dead part, 0 .. 1
		float power = 1.0f; ///< the game's own curve past it
		float feel = 1.0f; ///< the curve wanted: 1 is a straight line
		bool operator==(const StickCurve&) const = default;
	};

	/// Left and right on the left stick, while the head turns the camera. The camera driver's.
	inline std::atomic<bool> s_steer_on{false};
	inline std::atomic<float> s_steer_dead{0.0f}, s_steer_power{1.0f}, s_steer_feel{1.0f};

	/// How far the stick is (0 .. 1) to how far the pad says it is. `scale`: what the pad multiplies it by after this.
	inline float BendStick(const StickCurve& c, float at, float scale)
	{
		constexpr float kRest = 0.01f;
		if (!(at > kRest) || !(scale > 0.0f))
			return 0.0f;
		const float wanted = std::pow(std::min(at, 1.0f), c.feel);
		return std::min((c.dead + (1.0f - c.dead) * std::pow(wanted, 1.0f / c.power)) / scale, 1.0f);
	}
} // namespace VR
