// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0
// A car's inside of the 1980s for Vice City, PSXR's own model: made by tools (vicecity cabin builder), drawn by ViceCity.cpp
// with the game's own routine for loose triangles. Metres from the driver's eyes: x right, y forward, z up.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace VR::GameDriver::Games::Cabin
{
	enum Mat : uint8_t
	{
		kDashTop, kVinyl, kVelour, kPleat, kWood, kGrain, kChrome, kBlack, kGloss, kCarpet, kLiner, kPaint, kFace, kMark, kNeedle,
		kLcd, kButton, kAmber, kRubber, kRim, kGlass, kSkin, kRed,
		kSegment = 32, ///< four digits of seven, then the colon
		kBar = 64,     ///< ten bands of five lights, from the bottom
		kMats = 128,
	};
	enum Group : uint8_t
	{
		kStill,
		kWheel,  ///< turns about kWheelAt; x right, y up in the rim's plane, z to the driver
		kSpeed,  ///< the needles: as they stand at zero, turned about their middles
		kRevs,
		kRoof,   ///< left out of an open car
	};

	struct Vertex
	{
		int16_t at[3]; ///< tenths of a millimetre
		int8_t n[3];
		uint8_t mat, group;
		uint8_t sky;  ///< how much of the outside's light it gets
		uint8_t open; ///< how open it is to the cabin
	};
	struct Batch
	{
		uint16_t first, count;   ///< vertices
		uint32_t index, indices; ///< into the index list, which counts from `first`
		uint8_t group;
	};

	constexpr float kUnit = 1e-4f;
	constexpr float kWheelAt[3] = {0, 0.42f, -0.36f};
	constexpr float kWheelUp[3] = {0, 0.4229f, 0.9062f};
	constexpr float kSpeedAt[3] = {-0.077f, 0.6150f, -0.335f};
	constexpr float kRevsAt[3] = {0.077f, 0.6150f, -0.335f};
	constexpr float kGaugeN[3] = {0, -0.90f, 0.4359f}; ///< the gauges face the eyes

	struct Rgb
	{
		float r, g, b;
		Rgb operator*(float s) const { return {r * s, g * s, b * s}; }
		Rgb operator*(Rgb o) const { return {r * o.r, g * o.g, b * o.b}; }
		Rgb operator+(Rgb o) const { return {r + o.r, g + o.g, b + o.b}; }
	};

	struct Light
	{
		Rgb sky{1, 1, 1};           ///< the light outside
		Rgb ground{0.42f, 0.4f, 0.37f};
		float lamps = 0;            ///< the dash's own lights, 0 by day .. 1
		Rgb paint{0.6f, 0.05f, 0.05f};
		int trim = 0;
		uint32_t segments = 0;      ///< a bit for each part of the clock
		uint8_t bars[10] = {};      ///< 0..5
		bool radio = true;
	};

	struct Trim
	{
		Rgb dash, vinyl, velour, pleat, carpet, liner;
	};
	inline constexpr Trim kTrims[] = {
		{{0.13f, 0.045f, 0.05f}, {0.36f, 0.07f, 0.085f}, {0.40f, 0.08f, 0.10f}, {0.52f, 0.13f, 0.15f}, {0.20f, 0.04f, 0.05f}, {0.62f, 0.52f, 0.48f}},  // burgundy
		{{0.17f, 0.10f, 0.055f}, {0.56f, 0.37f, 0.21f}, {0.60f, 0.42f, 0.26f}, {0.70f, 0.52f, 0.34f}, {0.30f, 0.19f, 0.11f}, {0.70f, 0.62f, 0.50f}},   // tan
		{{0.035f, 0.06f, 0.11f}, {0.10f, 0.19f, 0.36f}, {0.12f, 0.23f, 0.42f}, {0.20f, 0.33f, 0.54f}, {0.05f, 0.09f, 0.18f}, {0.52f, 0.56f, 0.62f}},    // blue
		{{0.05f, 0.05f, 0.055f}, {0.11f, 0.11f, 0.12f}, {0.20f, 0.20f, 0.22f}, {0.33f, 0.33f, 0.36f}, {0.07f, 0.07f, 0.08f}, {0.50f, 0.49f, 0.47f}},    // charcoal
		{{0.20f, 0.20f, 0.20f}, {0.80f, 0.77f, 0.70f}, {0.82f, 0.79f, 0.72f}, {0.90f, 0.87f, 0.80f}, {0.45f, 0.10f, 0.12f}, {0.78f, 0.75f, 0.68f}},     // white
	};

	/// One vertex's colour. `n`: its direction in the car; `to_eye`: the way to the eyes (the origin, near enough).
	inline Rgb Shade(const Light& l, uint8_t mat, const float* n, const float* at, float sky, float open)
	{
		const Trim& t = kTrims[l.trim];
		const Rgb outside = l.sky * (0.55f + 0.45f * std::clamp(n[2] * 0.5f + 0.5f, 0.0f, 1.0f)) + l.ground * l.sky * 0.15f;
		Rgb light = outside * (sky * 1.15f) + l.sky * (0.20f * open) + Rgb{0.012f, 0.016f, 0.02f};
		light = light + Rgb{0.05f, 0.075f, 0.055f} * (l.lamps * open * std::clamp(1.1f - 1.2f * std::abs(at[0] - 0.1f), 0.0f, 1.0f)); // off the dials
		Rgb c{0.5f, 0.5f, 0.5f};
		float shine = 0, power = 0; // what a smooth cover gives back of the sky
		const auto glow = [&](Rgb day, Rgb night) { return day * (1 - l.lamps) + night * l.lamps; };
		if (mat >= kBar && mat < kBar + 50)
		{
			const int band = (mat - kBar) / 5, step = (mat - kBar) % 5;
			const Rgb on = step < 3 ? Rgb{0.15f, 1.0f, 0.35f} : step == 3 ? Rgb{1.0f, 0.8f, 0.1f} : Rgb{1.0f, 0.18f, 0.1f};
			return on * (l.radio && l.bars[band] > step ? 1.0f : 0.07f);
		}
		if (mat >= kSegment && mat < kSegment + 29)
			return Rgb{0.35f, 1.0f, 0.75f} * ((l.segments >> (mat - kSegment)) & 1 ? 1.0f : 0.06f);
		switch (mat)
		{
			case kDashTop: c = t.dash; shine = 0.10f; power = 3; break;
			case kVinyl: c = t.vinyl; shine = 0.09f; power = 3; break;
			case kVelour: c = t.velour; break;
			case kPleat: c = t.pleat; break;
			case kWood: c = {0.40f, 0.20f, 0.085f}; shine = 0.22f; power = 4; break;
			case kGrain: c = {0.22f, 0.095f, 0.04f}; shine = 0.22f; power = 4; break;
			case kChrome: c = {0.16f, 0.16f, 0.17f}; shine = 1.0f; power = 0; break;
			case kBlack: c = {0.055f, 0.055f, 0.06f}; shine = 0.08f; power = 3; break;
			case kGloss: c = {0.022f, 0.022f, 0.026f}; shine = 0.16f; power = 5; break;
			case kCarpet: c = t.carpet; break;
			case kLiner: c = t.liner; break;
			case kPaint: c = l.paint; shine = 0.30f; power = 4; break;
			case kFace: return Rgb{0.02f, 0.022f, 0.026f} + light * Rgb{0.03f, 0.03f, 0.035f};
			case kMark: return glow({0.86f, 0.88f, 0.84f}, {0.45f, 1.0f, 0.70f}) * std::max(l.lamps, std::min(1.0f, 0.35f + light.g));
			case kNeedle: return {1.0f, 0.36f, 0.08f};
			case kLcd: return l.radio ? Rgb{0.02f, 0.09f, 0.075f} : Rgb{0.03f, 0.04f, 0.04f};
			case kButton: c = {0.34f, 0.34f, 0.36f}; shine = 0.12f; power = 3; break;
			case kAmber: return glow({0.75f, 0.45f, 0.12f}, {1.0f, 0.55f, 0.12f}) * std::max(l.lamps, std::min(1.0f, 0.3f + light.g));
			case kRubber: c = {0.03f, 0.03f, 0.03f}; break;
			case kRim: c = {0.075f, 0.07f, 0.07f}; shine = 0.13f; power = 3; break;
			case kGlass: c = {0.03f, 0.035f, 0.045f}; shine = 0.75f; power = 0; break;
			case kRed: c = {0.8f, 0.04f, 0.03f}; break;
			default: break;
		}
		Rgb out = c * light;
		if (shine > 0)
		{
			const float d = std::max(1e-3f, std::sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]));
			const float v[3] = {-at[0] / d, -at[1] / d, -at[2] / d};
			const float nv = v[0] * n[0] + v[1] * n[1] + v[2] * n[2];
			const float up = 2 * nv * n[2] - v[2], fwd = 2 * nv * n[1] - v[1]; // where a mirror there would look
			const float edge = power > 0 ? 0.25f + 0.75f * std::pow(1 - std::min(1.0f, std::abs(nv)), power) : 1.0f;
			// The world as chrome shows it: sky over a dark line over the ground, brighter to the front.
			const float s = std::clamp(up * 4 + 0.5f, 0.0f, 1.0f);
			const float line = 1 - 0.75f * std::max(0.0f, 1 - std::abs(up + 0.08f) * 7);
			const Rgb seen = (l.sky * (0.95f * s * (0.65f + 0.35f * std::clamp(fwd, -1.0f, 1.0f))) + l.ground * l.sky * (0.6f * (1 - s))) * line;
			out = out + seen * (shine * edge * (0.30f + 0.70f * std::min(1.0f, open * 0.5f + sky)));
		}
		return out;
	}

	/// Linear light to the game's byte: a soft shoulder, so that nothing burns out.
	inline uint8_t Byte(float v)
	{
		v = v < 0 ? 0 : v;
		const float s = v < 0.7f ? v : 0.7f + 0.3f * (1 - std::exp(-(v - 0.7f) / 0.3f));
		return static_cast<uint8_t>(std::clamp(std::pow(s, 1 / 1.9f) * 255.0f, 0.0f, 255.0f));
	}

#include "ViceCabinMesh.inc"
}
