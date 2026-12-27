// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-License-Identifier: GPL-3.0

// PSXR: cut down from PenguinScreen2's FovCore and FovMath; see LensLever.h.

#include "VR/LensLever.h"
#include "VR/GuestRam.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace VR
{
	namespace
	{
		float HalfTan(float deg) { return std::tan(deg * (3.14159265358979323846f / 360.0f)); }

		std::optional<float> Read(MemoryInterface& mem, u32 address)
		{
			return GuestRam::DecodeGuestValue(mem, address, ProfileDB::CameraEncoding::F32);
		}

		void Write(MemoryInterface& mem, u32 address, float v)
		{
			GuestRam::EncodeAndWrite(mem, address, v, ProfileDB::CameraEncoding::F32);
		}
	}

	bool FitLens(ProfileDB::LensLever& lever)
	{
		lever.k = 0.0f;
		if (lever.pairs.size() < 2)
			return false;
		double sum = 0.0;
		for (const auto& [constant, deg] : lever.pairs)
		{
			if (!std::isfinite(constant) || !(constant > 0.0f) || !(deg > 1.0f && deg < 179.0f))
				return false;
			if (lever.angle && !(constant < 179.0f))
				return false;
			sum += lever.angle ? static_cast<double>(HalfTan(deg)) / HalfTan(constant) :
			                     static_cast<double>(constant) * HalfTan(deg);
		}
		lever.k = static_cast<float>(sum / static_cast<double>(lever.pairs.size()));
		return std::isfinite(lever.k) && lever.k > 0.0f;
	}

	float LensConstant(const ProfileDB::LensLever& lever, float half_tan)
	{
		float lo = std::numeric_limits<float>::infinity(), hi = 0.0f;
		for (const auto& pair : lever.pairs)
		{
			lo = std::min(lo, pair.first);
			hi = std::max(hi, pair.first);
		}
		const float value = lever.angle ? std::atan(half_tan / lever.k) * (360.0f / 3.14159265358979323846f) : lever.k / half_tan;
		return std::clamp(value, lo, hi);
	}

	bool LensHold::Step(const ProfileDB::LensLever& lever, float half_tan, MemoryInterface& mem)
	{
		m_saved = false;
		const bool scene = std::isfinite(half_tan) && half_tan > 0.05f && lever.k > 0.0f &&
		                   GuestRam::GuardListPass(mem, lever.when);
		if (scene == m_scene)
			m_pending = 0;
		else if (++m_pending >= kDebounceVsyncs)
		{
			m_scene = scene;
			m_pending = 0;
		}
		if (!m_scene)
		{
			Release(mem);
			return false;
		}
		if (!scene)
			return m_held; // perhaps gone: no new write until that is settled

		const std::optional<float> now = Read(mem, lever.address);
		if (!now.has_value())
			return m_held;
		if (!m_held || m_address != lever.address || now.value() != m_written)
			m_game = now.value(); // the game's own, or what it has written since
		m_held = true;
		m_address = lever.address;
		m_written = LensConstant(lever, half_tan);
		Write(mem, m_address, m_written);
		return true;
	}

	bool LensHold::Release(MemoryInterface& mem)
	{
		if (!m_held)
			return false;
		m_held = false;
		const std::optional<float> now = Read(mem, m_address);
		if (!now.has_value() || now.value() != m_written)
			return false; // the game wrote its own since
		Write(mem, m_address, m_game);
		return true;
	}

	void LensHold::Forget()
	{
		*this = LensHold{};
	}

	void LensHold::BeforeSave(MemoryInterface& mem)
	{
		if (!m_held)
			return;
		const std::optional<float> now = Read(mem, m_address);
		if (now.has_value() && now.value() == m_written)
		{
			Write(mem, m_address, m_game);
			m_saved = true;
		}
	}

	void LensHold::AfterSave(MemoryInterface& mem)
	{
		if (m_saved)
			Write(mem, m_address, m_written);
		m_saved = false;
	}
} // namespace VR
