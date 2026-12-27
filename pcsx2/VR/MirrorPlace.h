// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// A game's rear view mirror is a small picture it pastes flat on the screen, so it would go wherever the head turns.
// Put in the car instead: a rectangle that stands upright in front of the driver, seen from where the head looks.

#pragma once

#include <array>
#include <cmath>

namespace VR
{
	/// Any unit of length, from the driver's eyes with the head straight: right, up, ahead.
	struct MirrorShape
	{
		std::array<float, 3> centre{};
		float width = 0.0f;
		float height = 0.0f;
		float turn_deg = 0.0f; ///< about the vertical: its right end nearer the driver is more
		bool operator==(const MirrorShape&) const = default;
	};

	/// A corner in the view: -1 .. 1 from left to right and from top to bottom, and its distance ahead.
	struct MirrorCorner
	{
		float x = 0.0f, y = 0.0f, ahead = 0.0f;
	};

	/// Top left, top right, bottom left, bottom right; yaw left and pitch up are positive, tans of half the view.
	/// False: none of it is in the view, or too much of it is beside the head to be drawn.
	inline bool PlaceMirror(const MirrorShape& m, float yaw, float pitch, float tan_h, float tan_v, std::array<MirrorCorner, 4>& out)
	{
		if (!(tan_h > 0.0f) || !(tan_v > 0.0f))
			return false;
		const float turn = m.turn_deg * 0.017453293f;
		const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
		bool left = true, right = true, above = true, below = true; // all of it is past that edge
		for (int i = 0; i < 4; i++)
		{
			const float along = (i & 1) ? 0.5f * m.width : -0.5f * m.width;
			const float x = m.centre[0] + along * std::cos(turn);
			const float y = m.centre[1] + ((i & 2) ? -0.5f : 0.5f) * m.height;
			const float z = m.centre[2] - along * std::sin(turn);
			const float vx = x * cy + z * sy, level = z * cy - x * sy;
			const float vy = y * cp - level * sp, vz = y * sp + level * cp;
			if (!(vz > 0.01f))
				return false;
			MirrorCorner& c = out[i];
			c = {vx / (vz * tan_h), -vy / (vz * tan_v), vz};
			if (!(std::abs(c.x) < 6.0f) || !(std::abs(c.y) < 6.0f))
				return false;
			left = left && c.x < -1.0f;
			right = right && c.x > 1.0f;
			above = above && c.y < -1.0f;
			below = below && c.y > 1.0f;
		}
		return !(left || right || above || below);
	}
} // namespace VR
