// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0
// Hands and guns for Vice City in first person, PSXR's own models: made by tools (vicecity gun builder), posed and lit here,
// drawn by ViceCity.cpp with the game's own routine for loose triangles.
// Metres. A gun: x right, y along the barrel, z up, from the wrist that holds it. A hand: x across (a right hand's thumb at
// -x), y to the fingers, z out of its back, from the wrist; a left hand is the same one mirrored.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace VR::GameDriver::Games::Guns
{
	enum Mat : uint8_t
	{
		kBlued, kSteel, kBright, kMatte, kPolymer, kWood, kWoodDark, kRubber, kOlive, kBrass, kBore, kDot, kLens, kRed, kSkin, kNail, kGold, kMats
	};
	enum Part : uint8_t
	{
		kBody,
		kPump,    ///< slides back under the left hand
		kSlide,   ///< jumps back with a shot
		kSpin,    ///< turns about the line of the barrel
		kTrigger, ///< follows the finger
		kParts,
		kCuff = 16, ///< of the hand's bones the last: the palm, three to a finger from the forefinger to the little one, the thumb's, the arm's end
		kBones,
	};

	struct Vertex
	{
		int16_t at[3]; ///< tenths of a millimetre
		int8_t n[3];
		uint8_t mat;
		uint8_t bone, bone2, w2; ///< the hand's; a gun's part in `bone`
		uint8_t tone;            ///< 128: the material as it is; more on a worn edge
		uint8_t open;            ///< how open to the light
	};
	struct Batch
	{
		uint16_t first_lo, first_hi, count;
		uint32_t index, indices;
		uint8_t model;
		uint32_t First() const { return first_lo | static_cast<uint32_t>(first_hi) << 16; }
	};
	constexpr float kUnit = 1e-4f;

	struct V
	{
		float x = 0, y = 0, z = 0;
		V operator+(V b) const { return {x + b.x, y + b.y, z + b.z}; }
		V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
		V operator*(float s) const { return {x * s, y * s, z * s}; }
	};
	inline float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
	inline V Unit(V a)
	{
		const float l = std::sqrt(Dot(a, a));
		return l > 1e-9f ? a * (1 / l) : V{0, 0, 1};
	}
	/// A turn and a place.
	struct Frame
	{
		V x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, o;
		V Dir(V p) const { return x * p.x + y * p.y + z * p.z; }
		V At(V p) const { return o + Dir(p); }
		Frame operator*(const Frame& b) const { return {Dir(b.x), Dir(b.y), Dir(b.z), At(b.o)}; }
	};
	inline Frame Turned(V about, V axis, float a)
	{
		axis = Unit(axis);
		const float c = std::cos(a), s = std::sin(a);
		const auto turn = [&](V p) { return p * c + Cross(axis, p) * s + axis * (Dot(axis, p) * (1 - c)); };
		Frame f{turn({1, 0, 0}), turn({0, 1, 0}), turn({0, 0, 1}), {}};
		f.o = about - f.Dir(about);
		return f;
	}

	// ---- the hand ----

	struct Finger
	{
		V base;
		V along; ///< straight, as modelled
		V hinge; ///< a positive bend about it closes the hand
		float length[3];
		float radius, tip;
	};
	inline constexpr Finger kFingers[5] = {
		{{-0.0300f, 0.090f, 0.0005f}, {-0.03f, 1, 0}, {-1, 0, 0}, {0.043f, 0.026f, 0.022f}, 0.0097f, 0.0076f},
		{{-0.0095f, 0.094f, 0.0020f}, {0, 1, 0}, {-1, 0, 0}, {0.047f, 0.030f, 0.023f}, 0.0100f, 0.0078f},
		{{0.0110f, 0.090f, 0.0010f}, {0.02f, 1, 0}, {-1, 0, 0}, {0.043f, 0.028f, 0.022f}, 0.0095f, 0.0074f},
		{{0.0295f, 0.081f, -0.0020f}, {0.05f, 1, 0}, {-1, 0, 0}, {0.034f, 0.020f, 0.019f}, 0.0084f, 0.0064f},
		{{-0.0210f, 0.026f, -0.0070f}, {-0.62f, 0.76f, -0.20f}, {0.10f, 0.25f, -0.96f}, {0.044f, 0.034f, 0.029f}, 0.0125f, 0.0090f},
	};

	/// How the hand is held: each finger's three bends and how far it leans aside; the thumb's swing, its roll, and two bends.
	struct Pose
	{
		float bend[4][3];
		float lean[4];
		float thumb[3]; ///< its root turned about the hand's x, y and z
		float thumb_bend[2];
		static constexpr int kCount = 21;
		float* Raw() { return &bend[0][0]; }
		const float* Raw() const { return &bend[0][0]; }
	};
	static_assert(sizeof(Pose) == Pose::kCount * sizeof(float));
	inline Pose Mix(const Pose& a, const Pose& b, float t)
	{
		Pose p;
		for (int i = 0; i < Pose::kCount; i++)
			p.Raw()[i] = a.Raw()[i] + (b.Raw()[i] - a.Raw()[i]) * t;
		return p;
	}
	inline constexpr Pose kOpen = {{{0.18f, 0.20f, 0.12f}, {0.16f, 0.22f, 0.14f}, {0.20f, 0.26f, 0.16f}, {0.26f, 0.28f, 0.18f}}, {-0.06f, -0.01f, 0.03f, 0.09f}, {0, 0.25f, 0}, {0.12f, 0.12f}};
	inline constexpr Pose kEasy = {{{0.42f, 0.55f, 0.30f}, {0.52f, 0.66f, 0.36f}, {0.60f, 0.72f, 0.40f}, {0.66f, 0.74f, 0.42f}}, {-0.02f, 0, 0.01f, 0.03f}, {0, 0.55f, -0.10f}, {0.25f, 0.30f}};
	inline constexpr Pose kFist = {{{1.45f, 1.75f, 1.05f}, {1.50f, 1.75f, 1.05f}, {1.52f, 1.75f, 1.05f}, {1.55f, 1.70f, 1.05f}}, {0, 0, 0, 0}, {-0.30f, 1.00f, -0.55f}, {0.55f, 0.75f}};
	inline constexpr Pose kPoint = {{{0.10f, 0.10f, 0.06f}, {1.45f, 1.70f, 1.0f}, {1.50f, 1.72f, 1.0f}, {1.52f, 1.70f, 1.0f}}, {0, 0, 0, 0}, {-0.25f, 0.95f, -0.45f}, {0.55f, 0.65f}};
	/// Round a pistol's grip, the forefinger along the trigger; and that finger pulled.
	inline constexpr Pose kGrip = {{{0.30f, 1.00f, 0.45f}, {1.25f, 1.40f, 0.75f}, {1.30f, 1.38f, 0.75f}, {1.30f, 1.30f, 0.75f}}, {-0.13f, 0, 0, 0}, {0.02f, 0.80f, -0.42f}, {0.22f, 0.42f}};
	inline constexpr Pose kPulled = {{{0.52f, 1.35f, 0.72f}, {1.27f, 1.42f, 0.77f}, {1.32f, 1.40f, 0.77f}, {1.32f, 1.32f, 0.77f}}, {-0.13f, 0, 0, 0}, {0.02f, 0.80f, -0.42f}, {0.24f, 0.46f}};
	/// Under a barrel or round a pump: a wide hold, the thumb up the near side. And a bar as thick as a wheel's rim.
	inline constexpr Pose kHold = {{{0.92f, 0.95f, 0.50f}, {0.95f, 0.98f, 0.52f}, {0.98f, 0.98f, 0.52f}, {1.02f, 0.98f, 0.52f}}, {-0.05f, -0.01f, 0.02f, 0.06f}, {0.10f, 0.95f, 0.15f}, {0.15f, 0.25f}};
	inline constexpr Pose kBar = {{{1.18f, 1.45f, 0.85f}, {1.20f, 1.45f, 0.85f}, {1.22f, 1.45f, 0.85f}, {1.25f, 1.42f, 0.85f}}, {0, 0, 0, 0}, {0.0f, 1.0f, -0.15f}, {0.35f, 0.45f}};

	/// Where each bone is, from the hand as modelled to the hand as held.
	/// `elbow`: which way it lies, in the hand's own directions.
	inline void PoseHand(const Pose& p, Frame* bones, V elbow = {0, -1, 0})
	{
		bones[0] = bones[kCuff] = {};
		if (const V to = Unit(elbow), axis = Cross({0, -1, 0}, to); Dot(axis, axis) > 1e-6f)
			bones[kCuff] = Turned({0, -0.012f, 0}, axis, std::min(1.3f, std::acos(std::clamp(-to.y, -1.0f, 1.0f))));
		for (int i = 0; i < 5; i++)
		{
			const Finger& f = kFingers[i];
			const V along = Unit(f.along), hinge = Unit(f.hinge);
			V joint = f.base;
			Frame at;
			if (i < 4)
				at = Turned(joint, {0, 0, 1}, -p.lean[i]) * Turned(joint, hinge, p.bend[i][0]);
			else
				at = Turned(joint, {1, 0, 0}, p.thumb[0]) * Turned(joint, {0, 0, 1}, p.thumb[2]) * Turned(joint, {0, 1, 0}, -p.thumb[1]);
			bones[1 + 3 * i] = at;
			for (int k = 1; k < 3; k++)
			{
				joint = joint + along * f.length[k - 1];
				at = at * Turned(joint, hinge, i < 4 ? p.bend[i][k] : p.thumb_bend[k - 1]);
				bones[1 + 3 * i + k] = at;
			}
		}
	}

	// ---- the guns ----

	enum HoldKind : uint8_t
	{
		kNoHold,
		kUnder,  ///< the left palm under it
		kUpright,///< round a handle that stands up or down
	};
	struct Gun
	{
		uint8_t type;     ///< the game's number for it
		V muzzle;
		float pitch;      ///< how far the right hand leans forward over the grip
		HoldKind hold;
		V fore;           ///< the middle of where the left hand holds it
		float fore_long;  ///< it can hold it this far before or behind that
		float fore_wide;  ///< half as wide as it is there
		float pump;       ///< how far the pump goes back
		float slide;      ///< how far the slide or bolt does
	};
	inline constexpr Gun kGuns[] = {
		{17, {0, 0.262f, 0.078f}, 0, kNoHold, {}, 0, 0, 0, 0.040f},
		{18, {0, 0.310f, 0.084f}, 0, kNoHold, {}, 0, 0, 0, 0},
		{19, {0, 0.820f, 0.086f}, 0.42f, kUnder, {0, 0.470f, 0.050f}, 0.03f, 0.022f, 0.085f, 0},
		{20, {0, 0.800f, 0.092f}, 0, kUnder, {0, 0.440f, 0.054f}, 0.05f, 0.030f, 0, 0.050f},
		{21, {0, 0.520f, 0.086f}, 0.15f, kUnder, {0, 0.360f, 0.050f}, 0.02f, 0.022f, 0.075f, 0},
		{22, {0, 0.390f, 0.082f}, 0, kNoHold, {}, 0, 0, 0, 0.030f},
		{23, {0, 0.330f, 0.082f}, 0, kNoHold, {}, 0, 0, 0, 0.035f},
		{24, {0, 0.440f, 0.080f}, 0, kNoHold, {}, 0, 0, 0, 0.030f},
		{25, {0, 0.480f, 0.080f}, 0, kNoHold, {}, 0, 0, 0, 0.035f},
		{26, {0, 0.730f, 0.084f}, 0, kUnder, {0, 0.400f, 0.080f}, 0.08f, 0.026f, 0, 0.035f},
		{27, {0, 0.790f, 0.074f}, 0.42f, kUnder, {0, 0.400f, 0.050f}, 0.08f, 0.022f, 0, 0.045f},
		{28, {0, 0.880f, 0.080f}, 0.42f, kUnder, {0, 0.400f, 0.050f}, 0.08f, 0.022f, 0, 0},
		{29, {0, 0.880f, 0.084f}, 0, kUnder, {0, 0.390f, 0.064f}, 0.08f, 0.026f, 0, 0.040f},
		{30, {0, 0.620f, 0.116f}, 0, kUpright, {0, 0.300f, 0.000f}, 0.02f, 0.016f, 0, 0},
		{31, {0, 0.720f, 0.090f}, 0, kUnder, {0, 0.400f, 0.070f}, 0.06f, 0.026f, 0, 0},
		{32, {0, 0.860f, 0.088f}, 0, kUnder, {0, 0.420f, 0.066f}, 0.06f, 0.033f, 0, 0.040f},
		{33, {0, 0.800f, 0.105f}, 0, kUpright, {0, 0.270f, 0.240f}, 0.02f, 0.016f, 0, 0},
		{34, {0, 0.080f, 0.060f}, 0, kNoHold, {}, 0, 0, 0, 0},
	};
	/// The model numbers: 0 the hand, then the guns in their order.
	inline int ModelOf(uint32_t type)
	{
		for (int i = 0; i < static_cast<int>(std::size(kGuns)); i++)
		{
			if (kGuns[i].type == type)
				return i + 1;
		}
		return 0;
	}

	/// That hand's fingers: the forefinger reaches up to the trigger from a grip that leans.
	inline Pose GripPose(const Gun& g, float pull)
	{
		Pose p = Mix(kGrip, kPulled, pull);
		p.lean[0] -= (g.type >= 27 ? 0.10f : 0.58f) * g.pitch;
		return p;
	}
	/// The right hand on a grip that leans forward by `pitch`, in the gun's own directions.
	inline Frame GripFrame(float pitch)
	{
		// The back of the hand to the right, its thumb up; the grip passes through the palm.
		const float c = std::cos(pitch), s = std::sin(pitch);
		const V palm{0.0f, 0.078f - 0.045f * pitch, 0.050f * pitch};
		Frame f;
		f.y = {-0.10f, c, -s};
		f.y = Unit(f.y);
		f.z = Unit(V{1, 0.10f, 0} - f.y * Dot(V{1, 0.10f, 0}, f.y));
		f.x = Cross(f.y, f.z);
		f.o = palm - f.Dir({0.0f, 0.070f, -0.0310f});
		return f;
	}
	/// The left hand's, as a mirrored right one: `at` where along the gun.
	inline Frame ForeFrame(const Gun& g, V at)
	{
		Frame f;
		V palm;
		if (g.hold == kUpright)
		{
			f.y = Unit({0.25f, 0.97f, 0});
			f.z = Unit(V{-1, 0.25f, 0});
			palm = {0.0f, 0.072f, -(0.0135f + g.fore_wide)};
		}
		else
		{
			f.y = Unit({0.72f, 0.68f, 0.12f});
			const V back{-0.45f, 0, -0.89f};
			f.z = Unit(back - f.y * Dot(back, f.y));
			palm = {0.0f, 0.066f, -(0.0135f + g.fore_wide)};
		}
		f.x = Cross(f.y, f.z);
		f.o = at - f.Dir(palm);
		return f;
	}

	// ---- light ----

	struct Rgb
	{
		float r, g, b;
		Rgb operator*(float s) const { return {r * s, g * s, b * s}; }
		Rgb operator*(Rgb o) const { return {r * o.r, g * o.g, b * o.b}; }
		Rgb operator+(Rgb o) const { return {r + o.r, g + o.g, b + o.b}; }
	};
	/// The game's own lamps, as it has them for the people it draws: numbers as they are on the screen, not true light.
	struct Light
	{
		Rgb ambient{0.35f, 0.35f, 0.38f};
		int count = 0;
		struct Lamp
		{
			V from;
			Rgb colour;
		} lamp[8];
	};
	struct Look
	{
		Rgb colour;
		float shine; ///< how much of the world it gives back, seen straight on
		float edge;  ///< more of that along the rim
		int tight;   ///< how small the lamps' spots on it are: 2 to this power
	};
	inline constexpr Look kLooks[kMats] = {
		{{0.150f, 0.158f, 0.185f}, 0.20f, 0.50f, 4}, // blued
		{{0.300f, 0.305f, 0.315f}, 0.20f, 0.45f, 4}, // steel
		{{0.520f, 0.525f, 0.530f}, 0.45f, 0.50f, 5}, // bright
		{{0.225f, 0.228f, 0.235f}, 0.09f, 0.30f, 2}, // matte
		{{0.155f, 0.155f, 0.160f}, 0.08f, 0.34f, 3}, // polymer
		{{0.470f, 0.255f, 0.125f}, 0.09f, 0.40f, 4}, // wood
		{{0.300f, 0.150f, 0.075f}, 0.09f, 0.40f, 4}, // darker wood
		{{0.080f, 0.080f, 0.082f}, 0.02f, 0.12f, 2}, // rubber
		{{0.330f, 0.350f, 0.215f}, 0.05f, 0.25f, 3}, // olive
		{{0.720f, 0.530f, 0.220f}, 0.35f, 0.40f, 5}, // brass
		{{0.020f, 0.020f, 0.022f}, 0.00f, 0.00f, 2}, // a hole
		{{0.950f, 0.950f, 0.900f}, 0.00f, 0.00f, 2}, // a sight's dot
		{{0.060f, 0.070f, 0.120f}, 0.55f, 0.40f, 6}, // glass
		{{0.700f, 0.070f, 0.050f}, 0.10f, 0.30f, 3}, // red
		{{0.780f, 0.520f, 0.385f}, 0.03f, 0.16f, 3}, // skin
		{{0.880f, 0.660f, 0.560f}, 0.10f, 0.20f, 4}, // nail
		{{0.850f, 0.640f, 0.240f}, 0.45f, 0.40f, 5}, // gold
	};
	/// One vertex's colour; `n` its direction and `view` the way to the eyes, both in the world and of length 1.
	inline Rgb Shade(const Light& l, const Vertex& v, V n, V view)
	{
		const Look& k = kLooks[v.mat];
		const float open = v.open * (1 / 255.0f);
		Rgb light = l.ambient * (0.30f + 0.70f * open) * (0.90f + 0.10f * n.z);
		const float nv = std::clamp(Dot(n, view), 0.0f, 1.0f);
		const V r = n * (2 * Dot(n, view)) - view;
		const float rim = (1 - nv) * (1 - nv);
		const float gives = (k.shine + k.edge * rim * rim) * open;
		// What a smooth thing shows: the bright sky over a dark ground, and the lamps.
		const float up = std::clamp(r.z * 1.6f + 0.45f, 0.0f, 1.0f);
		Rgb seen = l.ambient * (0.35f + 1.5f * up * up);
		for (int i = 0; i < l.count; i++)
		{
			const float d = Dot(n, l.lamp[i].from);
			if (d > 0)
				light = light + l.lamp[i].colour * (d * (0.45f + 0.55f * open));
			float s = std::max(0.0f, Dot(r, l.lamp[i].from));
			for (int t = 0; t < k.tight; t++)
				s *= s;
			seen = seen + l.lamp[i].colour * (s * 1.6f);
		}
		const float tone = v.tone * (1 / 128.0f);
		return k.colour * tone * light + seen * (gives * std::min(1.6f, tone));
	}
	/// To the screen's byte; what is too bright bends over instead of burning out.
	inline uint32_t Byte(float v)
	{
		v = std::max(v, 0.0f);
		const float over = v - 0.62f;
		return static_cast<uint32_t>((over < 0 ? v : 0.62f + over / (1.0f + over * 2.7f)) * 255.0f + 0.5f) & 0xFF;
	}

#ifndef PSXR_GUN_BUILDER
#include "ViceGunsMesh.inc"
#endif
}
