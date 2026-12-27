// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// What a game puts over the world is on a flat screen's edges, out of the way; round a head it is in the way. A profile
// says which pieces go and which one moves (follow `hudTrim`), triangle by triangle: games draw several boxes at once.

#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace VR
{
	struct HudTrim
	{
		std::array<float, 4> box{}; ///< left, top, right, bottom, in the game's pixels: triangles with their middle in it
		std::array<float, 2> z{}; ///< the depths the game draws this at, lowest and highest
		std::array<float, 2> move{}; ///< to the right and down, in the game's pixels
		bool stays = false; ///< moved; otherwise not drawn
		bool early = false; ///< drawn before the world is (a sun's glare), so in whatever picture
		bool operator==(const HudTrim&) const = default;
	};

	constexpr std::uint32_t kHudTrims = 12;
	/// The camera driver's, while the head turns the camera; written with the count at 0 only.
	inline std::array<HudTrim, kHudTrims> s_hud_trims{};
	inline std::atomic<std::uint32_t> s_hud_trim_count{0};

	/// The first that has a triangle's middle, or null. `in_world`: in the picture the world was last seen drawn in.
	inline const HudTrim* FindHudTrim(const HudTrim* trims, std::uint32_t count, float x, float y, float z_low, float z_high,
		bool in_world = true)
	{
		for (std::uint32_t i = 0; i < count; i++)
		{
			const HudTrim& t = trims[i];
			if ((in_world || t.early) && z_low >= t.z[0] && z_high <= t.z[1] && x >= t.box[0] && x < t.box[2] && y >= t.box[1] && y < t.box[3])
				return &t;
		}
		return nullptr;
	}
} // namespace VR
