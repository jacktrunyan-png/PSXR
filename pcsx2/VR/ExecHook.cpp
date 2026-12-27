// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-License-Identifier: GPL-3.0

// PSXR: ported from PenguinScreen2 (PenguinVRLab/PenguinScreen2, pcsx2/VR/ExecHook.cpp); see ExecHook.h for what is
// left out and how the hook is reached here.

#include "VR/ExecHook.h"

#include "Config.h"
#include "Memory.h"
#include "R5900.h"

#include "common/Console.h"

#include <bit>

namespace VR::ExecHook
{
	namespace Detail
	{
		std::atomic<u32> s_pc{0};
		std::atomic<u32> s_op{0};
	}

	namespace
	{
		Spec s_spec;
		Head s_head;
		Visit s_visit;
		u64 s_hits = 0;
		bool s_stale_said = false;

		bool InRam(u32 a, u32 bytes)
		{
			return a >= 0x00010000u && (a & 3) == 0 && a <= Ps2MemSize::ExposedRam - bytes;
		}
	}

	bool Supported()
	{
#ifdef ARCH_ARM64
		return CHECK_EEREC;
#else
		return false;
#endif
	}

	bool Armed()
	{
		return Detail::s_pc.load(std::memory_order_relaxed) != 0;
	}

	const Spec& ArmedSpec()
	{
		return s_spec;
	}

	bool Arm(const Spec& spec, const char** why)
	{
		const auto refuse = [why](const char* text) {
			if (why)
				*why = text;
			return false;
		};
		if (Armed() && s_spec == spec)
			return true;
		Disarm();

		if (!Supported())
			return refuse("needs the ARM64 EE recompiler");
		if (!InRam(spec.pc, 4))
			return refuse("the hook isn't the address of an instruction in main RAM");
		if (spec.expect_op == 0)
			return refuse("no `expect` word");
		if (spec.target_reg == 0 || spec.target_reg > 31 || spec.eye_reg > 31 || spec.eye_reg == spec.target_reg)
			return refuse("its registers make no sense");
		for (const Gate& g : spec.gates)
		{
			if (g.width != 0 && ((g.width != 1 && g.width != 2 && g.width != 4) || (g.address & (g.width - 1)) != 0 ||
									g.address < 0x00010000u || g.address > Ps2MemSize::ExposedRam - g.width))
				return refuse("a gate can't be read");
		}
		if (memRead32(spec.pc) != spec.expect_op)
			return refuse("the game doesn't hold the expected instruction there");
		if (HasDelaySlot(memRead32(spec.pc - 4)))
			return refuse("the instruction is in a branch's delay slot");

		s_spec = spec;
		s_head = Head{};
		s_visit = Visit{};
		s_hits = 0;
		s_stale_said = false;
		Detail::s_op.store(spec.expect_op, std::memory_order_relaxed);
		Detail::s_pc.store(spec.pc, std::memory_order_relaxed);
		// A block compiled over the address runs past it: drop it, and its successor ends there.
		Cpu->Clear(spec.pc, 1);
		return true;
	}

	bool Disarm()
	{
		const u32 pc = Detail::s_pc.exchange(0, std::memory_order_relaxed);
		if (pc == 0)
			return false;
		Detail::s_op.store(0, std::memory_order_relaxed);
		s_head = Head{};
		s_visit = Visit{};
		Cpu->Clear(pc, 1);
		return true;
	}

	void SetHead(const Head& head)
	{
		s_head = head;
	}

	const Visit& LastVisit()
	{
		return s_visit;
	}

	u64 Hits()
	{
		return s_hits;
	}

	void OnHit(u32 pc)
	{
		// Compiled code may outlive a disarm until its next dispatch.
		if (Detail::s_pc.load(std::memory_order_relaxed) != (pc & 0x1FFFFFFFu))
			return;
		if (s_hits++ == 0)
			Console.WriteLnFmt("(VR) look hook: the game reached {:#010x} for the first time since arming.", pc);
		if (!s_head.active)
			return;
		for (const Gate& g : s_spec.gates)
		{
			if (g.width == 0)
				continue;
			const u32 v = (g.width == 1) ? memRead8(g.address) : ((g.width == 2) ? memRead16(g.address) : memRead32(g.address));
			if (!GateHolds(g, v))
				return;
		}

		const bool direction = (s_spec.eye_reg == 0);
		const u32 target_at = cpuRegs.GPR.r[s_spec.target_reg].UL[0];
		const u32 eye_at = direction ? 0 : cpuRegs.GPR.r[s_spec.eye_reg].UL[0];
		if (!InRam(target_at, 12) || (!direction && (!InRam(eye_at, 12) || eye_at == target_at)))
		{
			if (!s_stale_said)
				Console.WarningFmt("(VR) look hook: the registers at {:#010x} don't hold a look vector ({:#010x}, {:#010x}); left alone.",
					pc, eye_at, target_at);
			s_stale_said = true;
			return;
		}
		float eye[3] = {}, target[3];
		for (u32 i = 0; i < 3; i++)
		{
			target[i] = std::bit_cast<float>(static_cast<u32>(memRead32(target_at + 4 * i)));
			if (!direction)
				eye[i] = std::bit_cast<float>(static_cast<u32>(memRead32(eye_at + 4 * i)));
		}
		if (!AimLookAt(eye, target, s_head.yaw_rad * s_spec.yaw_sign, s_head.pitch_rad * s_spec.pitch_sign))
			return;
		for (u32 i = 0; i < 3; i++)
			memWrite32(target_at + 4 * i, std::bit_cast<u32>(target[i]));
		if (s_visit.count++ == 0)
			Console.WriteLnFmt("(VR) look hook: first turn of the game's camera, yaw {:.1f} degrees.",
				s_head.yaw_rad * 57.29578f);
		s_visit.head = s_head;
	}
} // namespace VR::ExecHook
