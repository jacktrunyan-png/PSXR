// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0

// PSXR: the emulator's side of GameDriver.h.

#pragma once

#include "VR/GameDriver.h"

#include "common/Pcsx2Types.h"

#include <atomic>
#include <string>

namespace VR::GameDriver
{
	/// A driver goes by this name (a profile's camera.driver).
	bool Known(const std::string& name);

	/// Any thread: the headset and controllers from here on.
	void SetInput(const Input& in);
	/// The libretro thread: what the driver makes of the buttons (nothing while none is armed).
	void FilterPad(Pad& pad);
	/// The libretro thread: a shake asked for since the last call.
	bool TakeBuzz(int hand, float* strength, float* seconds);

	/// What the game's camera last took.
	struct Drawn
	{
		u32 count = 0; ///< moves with each picture
		u32 serial = 0;
		float tan_h = 0, tan_v = 0;
	};

	/// The EE thread, every armed vsync. False: the driver didn't take the game.
	bool Service(const std::string& name, const Input& in, bool state_loaded);
	/// The EE thread. `restore`: the game's memory is still its own.
	void Release(bool restore);
	const Drawn& LastDrawn();
	u32 FrameAge(const std::string& name);
	Hud HudRule();

	namespace Detail
	{
		inline constexpr int kHooks = 96;
		struct Hook
		{
			u32 pc;
			u32 op;
			int id;
		};
		extern Hook s_hooks[kHooks];
		extern std::atomic<int> s_count;
		extern u32 s_jump; ///< OnHit: the game goes on at cpuRegs.pc
	}

	/// The recompiler: a block at `pc` (physical), which holds `op`, starts with a hook.
	inline bool WantsBlockAt(u32 pc, u32 op)
	{
		const int n = Detail::s_count.load(std::memory_order_acquire);
		for (int i = 0; i < n; i++)
		{
			if (Detail::s_hooks[i].pc == pc)
				return Detail::s_hooks[i].op == op;
		}
		return false;
	}

	/// The recompiled code calls this at a hook, with the guest's registers in cpuRegs.
	void OnHit(u32 pc);
}
