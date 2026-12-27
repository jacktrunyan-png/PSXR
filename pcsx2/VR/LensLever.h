// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-License-Identifier: GPL-3.0

// PSXR: cut down from PenguinScreen2's FovCore and FovMath (PenguinVRLab/PenguinScreen2, pcsx2/VR): a profile's `fov`
// block for a game whose head look is a directLook hook. One lever, a float in guest RAM the game's lens comes from
// (model invtan: it goes down as the view gets wider), held at a field of view while a scene's guards pass, and handed
// back as the game had it when they don't. PenguinScreen2's other models, targets, ramps and rates are left out.

#pragma once

#include "VR/VRProfileDB.h"

#include "common/MemoryInterface.h"
#include "common/Pcsx2Types.h"

#include <optional>

namespace VR
{
	/// Works out calibration.k from the measured pairs. False: they give none.
	bool FitLens(ProfileDB::LensLever& lever);
	/// The lever's value for half the picture's width as a tangent, kept within what was measured.
	float LensConstant(const ProfileDB::LensLever& lever, float half_tan);

	class LensHold
	{
	public:
		/// The scene has to hold this many vsyncs before the lens changes, and be gone as many before it goes back.
		static constexpr u32 kDebounceVsyncs = 3;

		/// Each vsync, the EE thread. `half_tan`: what the headset wants to see (0: not known, the game keeps its own).
		/// True: the lever is held.
		bool Step(const ProfileDB::LensLever& lever, float half_tan, MemoryInterface& mem);
		/// The game's own value again, if ours is still there. True: it was put back.
		bool Release(MemoryInterface& mem);
		/// Guest memory isn't what it was (a state was loaded, the VM is gone): nothing to put back.
		void Forget();

		/// Around a save state, so the state holds the game's own value.
		void BeforeSave(MemoryInterface& mem);
		void AfterSave(MemoryInterface& mem);

		bool Held() const { return m_held; }
		float Written() const { return m_written; }
		float Game() const { return m_game; }

	private:
		bool m_held = false;
		bool m_saved = false;
		bool m_scene = false;
		u32 m_pending = 0;
		u32 m_address = 0;
		float m_game = 0.0f;
		float m_written = 0.0f;
	};
} // namespace VR
