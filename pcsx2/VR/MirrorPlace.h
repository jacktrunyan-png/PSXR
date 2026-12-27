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
		std::array<float, 4> screen{}; ///< where the game pastes it: left, top, right, bottom
		bool operator==(const MirrorShape&) const = default;
	};

	/// A corner in the view: -1 .. 1 from left to right and from top to bottom, and its distance ahead.
	struct MirrorCorner
	{
		float x = 0.0f, y = 0.0f, ahead = 0.0f;
	};

	/// How the car is seen: yaw left and pitch up are positive, tans of half the view.
	struct MirrorView
	{
		float yaw = 0.0f, pitch = 0.0f, tan_h = 0.0f, tan_v = 0.0f;
	};

	/// A point of it: 0 .. 1 from its left to its right and from its top to its bottom, a little past its edges too (its
	/// frame). False: beside or behind the head, where it can't be drawn.
	inline bool PlaceOnMirror(const MirrorShape& m, const MirrorView& v, float across, float down, MirrorCorner* out)
	{
		if (!(v.tan_h > 0.0f) || !(v.tan_v > 0.0f))
			return false;
		const float turn = m.turn_deg * 0.017453293f, along = (across - 0.5f) * m.width;
		const float x = m.centre[0] + along * std::cos(turn), y = m.centre[1] + (0.5f - down) * m.height;
		const float z = m.centre[2] - along * std::sin(turn);
		const float cy = std::cos(v.yaw), sy = std::sin(v.yaw), cp = std::cos(v.pitch), sp = std::sin(v.pitch);
		const float level = z * cy - x * sy, ahead = y * sp + level * cp;
		if (!(ahead > 0.01f))
			return false;
		*out = {(x * cy + z * sy) / (ahead * v.tan_h), (level * sp - y * cp) / (ahead * v.tan_v), ahead};
		return std::abs(out->x) < 6.0f && std::abs(out->y) < 6.0f;
	}

	/// Top left, top right, bottom left, bottom right. False: none of it is in the view, or it can't be drawn.
	inline bool PlaceMirror(const MirrorShape& m, const MirrorView& v, std::array<MirrorCorner, 4>& out)
	{
		bool left = true, right = true, above = true, below = true; // all of it is past that edge
		for (int i = 0; i < 4; i++)
		{
			MirrorCorner& c = out[i];
			if (!PlaceOnMirror(m, v, static_cast<float>(i & 1), static_cast<float>(i >> 1), &c))
				return false;
			left = left && c.x < -1.0f;
			right = right && c.x > 1.0f;
			above = above && c.y < -1.0f;
			below = below && c.y > 1.0f;
		}
		return !(left || right || above || below);
	}
} // namespace VR
