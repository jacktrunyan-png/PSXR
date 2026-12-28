// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// PSXR Immersive on PS2: each eye drawn from where it really is. The eyes look the same way as the game's
// camera, half the headset's eye distance to each side of it, so a point moves sideways by
//   half distance (game units) / (its distance from the camera * tan of half the horizontal field of view)
// of half the picture, the other way in each eye, and nothing far away moves. The GS sees 1 / distance as Q on
// textured triangles, and the same through Z once GSStereoProjection has the projection's Z = scale * Q + bias.

#pragma once

#include "GS/Renderers/Common/GSStereoProjection.h"
#include "GS/GSVector.h"

#include <atomic>
#include <optional>

namespace GSPsxrEyes
{
	/// Half the eye distance over tan of half the horizontal field of view, in game units. Below 0: off (the frame is
	/// not the head's, Geometry 3D's own depth). 0: on with no scale known, both eyes the same picture.
	/// Written by PSXRImmersive, read by the GS thread.
	inline std::atomic<float> s_shift{-1.0f};
	/// Immersive draws a picture for each eye, but this one is not the head's (a look game's menus and replays): the
	/// same picture for both, no depth of Geometry 3D's. Written by PSXRImmersive, read by the GS thread.
	inline std::atomic<bool> s_flat{false};
	/// 1 / distance (game units) the HUD is put at.
	inline std::atomic<float> s_hud_q{0.0f};

	/// Window Parallax in Geometry 3D (Azahar VR's g_holo_x and g_holo_frame): the head's sideways move from in
	/// front of the screen, half eye distances, right positive; 0 with the row off or no headset. s_head is the
	/// host's, any thread; s_head_frame is the GS thread's copy, one value for a whole game picture.
	inline std::atomic<float> s_head{0.0f};
	inline float s_head_frame = 0.0f;

	/// Eye-Tracked Convergence: the convergence it moved to, in place of GSConfig.StereoConvergence; 0 the
	/// option's. The host's, any thread; _frame is the GS thread's copy, as s_head_frame.
	inline std::atomic<float> s_live_convergence{0.0f};
	inline float s_live_convergence_frame = 0.0f;
	/// With it: how much nearer the whole world is drawn as it is, 1 brings the farthest point to the screen.
	inline std::atomic<float> s_live_nearer{0.0f};
	inline float s_live_nearer_frame = 0.0f;

	/// HUD Depth in Geometry 3D (Azahar VR's), -50 in front of the screen .. 50 behind it, 0 on it. kHudUnset: nobody
	/// asked, the fork's own UI depth.
	constexpr int kHudUnset = 1000;
	inline std::atomic<int> s_hud_depth{kHudUnset};
	constexpr float kMaxHudDepthNdc = 0.03f; // of half the picture's width, each eye at 50

	/// HUD Spacing in Immersive (Azahar VR's): the HUD's distance from the middle of the view, percent of the game's
	/// own, 0 .. 150. Written by PSXRImmersive, read by the GS thread, in Immersive's pictures only.
	inline std::atomic<int> s_hud_spacing_x{100};
	inline std::atomic<int> s_hud_spacing_y{100};
	/// A box of the view, percent (left, top, right, bottom from the low byte up), that HUD Spacing leaves alone; 0: none.
	/// The camera driver's, from the profile's `hudStay`.
	inline std::atomic<u32> s_hud_stay{0};
	/// Badges the game puts over things in its world (the buttons over NFL 2K5's receivers): square, alike in size, that
	/// many pixels of the game's across (least in the low byte, most in the next). HUD Spacing leaves them alone; 0: none.
	/// The camera driver's, from the profile's `hudMarkers`.
	inline std::atomic<u32> s_hud_markers{0};
	/// What HUD Spacing moves, the camera driver's, from the profile's follow `hudAll`. Usual: what looks like a piece of a
	/// HUD, one by one. All: everything put over the world with no depth test, tilted lettering too. None: a picture that
	/// is on the flat screen now, whose HUD stays the game's.
	enum HudRule : int
	{
		kHudUsual,
		kHudAll,
		kHudNone,
	};
	inline std::atomic<int> s_hud_rule{kHudUsual};
	/// The head turns the camera and the profile has a place in the car for the game's rear view mirror (follow `mirror`):
	/// what pastes it over the world goes there. The camera driver's.
	inline std::atomic<bool> s_mirror_on{false};

	inline bool Active()
	{
		return s_shift.load(std::memory_order_relaxed) >= 0.0f;
	}

	// tfx.glsl's stereo offset is separation * (1 - (d * 6e-11 - depth * 5e-4) * convergence). With these three it
	// is -separation * d * 6e-11, and d = Q * Factor() makes that the shift above.
	constexpr float kSeparation = 0.1f;
	constexpr float kConvergence = 1.0f;
	constexpr float kScreenDepth = -2000.0f;

	inline double Factor()
	{
		return static_cast<double>(s_shift.load(std::memory_order_relaxed)) / (kSeparation * 6e-11);
	}

	/// stereo_depth for a draw at its own depth: through Z when the projection is known, so every pass over the same
	/// geometry moves the same, else nothing moves (far away).
	inline GSVector4 World(const std::optional<GSStereoProjection::Mapping>& m)
	{
		if (!m || !(m->scale > 0))
			return GSVector4(0.0f, 0.0f, 1.0f, 0.0f);
		const double k = Factor() / m->scale;
		return GSVector4(static_cast<float>(k), static_cast<float>(-m->bias * k), 1.0f, 0.0f);
	}

	/// stereo_depth for the HUD: one distance.
	inline GSVector4 Hud()
	{
		return GSVector4(0.0f, static_cast<float>(Factor() * s_hud_q.load(std::memory_order_relaxed)), 1.0f, 0.0f);
	}
} // namespace GSPsxrEyes
