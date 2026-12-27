// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-License-Identifier: GPL-3.0

// PSXR: ported from PenguinScreen2 (PenguinVRLab/PenguinScreen2, pcsx2/VR/ExecHook.h): a hook on one EE instruction
// that turns the look vector (or eye and target) a game's camera code holds there, before the game builds its view
// from it. Only the AimLookAt action, its gates and its math are here; the register, matrix, record and audio
// actions are left out.
//
// PSXR: PenguinScreen2 reaches the hook through a breakpoint in the x86 recompiler. The ARM64 recompiler has none, so
// here it ends a block at the hook's address (WantsBlockAt), and the block that starts there calls OnHit first
// (recRecompile, iR5900-arm64.cpp). One hook at a time. Without the ARM64 recompiler: not supported, never armed.

#pragma once

#include "common/Pcsx2Types.h"

#include <atomic>
#include <cmath>

namespace VR::ExecHook
{
	/// A condition on a guest word, checked each time the hook is reached.
	struct Gate
	{
		u32 address = 0;
		u32 equals = 0;
		u8 width = 0; ///< 0: no gate
		bool not_equals = false;
	};
	inline constexpr int kGates = 2;

	inline bool GateHolds(const Gate& g, u32 value)
	{
		const u32 mask = (g.width == 1) ? 0xFFu : ((g.width == 2) ? 0xFFFFu : 0xFFFFFFFFu);
		const bool same = ((value & mask) == (g.equals & mask));
		return g.not_equals ? !same : same;
	}

	struct Spec
	{
		u32 pc = 0;
		u32 expect_op = 0; ///< the instruction the game must hold at pc
		u8 eye_reg = 0;    ///< 0: `target_reg` points at a direction, not at a point
		u8 target_reg = 0;
		float yaw_sign = 0.0f; ///< 1, -1, or 0: the axis isn't carried
		float pitch_sign = 0.0f;
		Gate gates[kGates];

		bool operator==(const Spec& o) const
		{
			if (pc != o.pc || expect_op != o.expect_op || eye_reg != o.eye_reg || target_reg != o.target_reg ||
				yaw_sign != o.yaw_sign || pitch_sign != o.pitch_sign)
				return false;
			for (int i = 0; i < kGates; i++)
			{
				if (gates[i].address != o.gates[i].address || gates[i].equals != o.gates[i].equals ||
					gates[i].width != o.gates[i].width || gates[i].not_equals != o.gates[i].not_equals)
					return false;
			}
			return true;
		}
	};

	/// The head as the hook applies it, and which head that was.
	struct Head
	{
		float yaw_rad = 0.0f; ///< limited, before the profile's sign
		float pitch_rad = 0.0f;
		u32 serial = 0; ///< HeadSnapshot::serial
		bool active = false;
	};

	/// The last time the hook turned the game's camera.
	struct Visit
	{
		u64 count = 0; ///< turns since arming (0: none)
		Head head;
	};

	inline constexpr float kMaxElevation = 1.5533430342749532f; // 89 degrees

	/// Turns the direction eye -> target about the vertical (y) axis by yaw and raises it by pitch, keeping its length.
	/// False: nothing changed (not finite, no length, or straight up or down, which has no heading).
	inline bool AimLookAt(const float eye[3], float target[3], float yaw_rad, float pitch_rad)
	{
		if (!std::isfinite(yaw_rad) || !std::isfinite(pitch_rad))
			return false;
		for (int i = 0; i < 3; i++)
		{
			if (!std::isfinite(eye[i]) || !std::isfinite(target[i]))
				return false;
		}
		const float dx = target[0] - eye[0], dy = target[1] - eye[1], dz = target[2] - eye[2];
		const float h = std::sqrt(dx * dx + dz * dz);
		const float len = std::sqrt(h * h + dy * dy);
		if (!std::isfinite(len) || !(len > 0.0f) || !(h > 1e-5f * len))
			return false;
		if (yaw_rad == 0.0f && pitch_rad == 0.0f)
			return true; // the game's own look, bit for bit
		const float cy = std::cos(yaw_rad), sy = std::sin(yaw_rad);
		const float x = dx * cy + dz * sy;
		const float z = -dx * sy + dz * cy;
		if (pitch_rad == 0.0f)
		{
			// PSXR: yaw alone leaves the height as it is, exactly.
			target[0] = eye[0] + x;
			target[2] = eye[2] + z;
			return true;
		}
		float e = std::atan2(dy, h) + pitch_rad;
		if (e > kMaxElevation)
			e = kMaxElevation;
		if (e < -kMaxElevation)
			e = -kMaxElevation;
		const float k = len * std::cos(e) / h;
		target[0] = eye[0] + x * k;
		target[1] = eye[1] + len * std::sin(e);
		target[2] = eye[2] + z * k;
		return true;
	}

	/// Whether an instruction has a delay slot. A hook on a delay slot can't start a block of its own.
	inline bool HasDelaySlot(u32 op)
	{
		const u32 opcode = op >> 26, rs = (op >> 21) & 31, rt = (op >> 16) & 31, funct = op & 63;
		if (opcode == 0)
			return funct == 8 || funct == 9; // JR, JALR
		if (opcode == 1)
			return rt < 4 || (rt >= 16 && rt < 20); // BLTZ .. BGEZALL
		if ((opcode >= 2 && opcode <= 7) || (opcode >= 20 && opcode <= 23))
			return true;                                            // J, JAL, the branches and the likely ones
		return opcode >= 16 && opcode <= 18 && rs == 8; // BC0x, BC1x, BC2x
	}

	/// This build and these settings can run a hook (the ARM64 EE recompiler).
	bool Supported();

	/// Everything below: the EE thread only.

	/// Arms the hook and drops the compiled code over its address. False: refused, and `why` says so. Arming what is
	/// already armed does nothing.
	bool Arm(const Spec& spec, const char** why);
	/// Takes the hook out and drops the compiled code over it. False: none was armed.
	bool Disarm();
	bool Armed();
	const Spec& ArmedSpec();
	/// The head the hook applies from here on.
	void SetHead(const Head& head);
	const Visit& LastVisit();
	/// Times the game reached the hook since arming, turned or not.
	u64 Hits();

	/// The recompiled code calls this, at the hook's address, with the guest's registers in cpuRegs.
	void OnHit(u32 pc);

	namespace Detail
	{
		extern std::atomic<u32> s_pc; // 0: none armed
		extern std::atomic<u32> s_op;
	}

	/// The recompiler: does the block at `pc` (physical), which holds `op`, start with the hook?
	inline bool WantsBlockAt(u32 pc, u32 op)
	{
		return pc != 0 && Detail::s_pc.load(std::memory_order_relaxed) == pc &&
		       Detail::s_op.load(std::memory_order_relaxed) == op;
	}
} // namespace VR::ExecHook
