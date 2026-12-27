// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// PSXR: the look hook (VR/ExecHook.h) in ARM64 recompiled code: where it runs, how often, what it sees of the guest's
// registers and what is left of them after it.

#include "harness/EeRecTestHarness.h"

#include "Config.h"
#include "Memory.h"
#include "R5900.h"
#include "VR/ExecHook.h"

#include <bit>
#include <cmath>
#include <gtest/gtest.h>

using namespace recompiler_tests;
using namespace mips;
using namespace mips::ee;
namespace Hook = VR::ExecHook;

namespace
{
	constexpr u32 kPc = RecompilerTestEnvironment::kProgramPc;
	constexpr u32 kLook = RecompilerTestEnvironment::kScratchAddr;
	constexpr u32 kGate = kLook + 0x40;
	constexpr u32 kHookOp = 0x27A20090; // ESPN NFL 2K5's: addiu v0, sp, 0x90
	static_assert(kHookOp == ADDIU(reg::v0, reg::sp, 0x90));
	constexpr float kQuarter = 1.57079633f;
	constexpr u32 kPins[] = {reg::sp, reg::v0, reg::v1, reg::a0, reg::a1, reg::a2, reg::s0, reg::s1};

	class EeRecExecHook : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			m_ee = EmuConfig.Cpu.Recompiler.EnableEE;
			EmuConfig.Cpu.Recompiler.EnableEE = true;
			Seed();
			h.WriteU32(kGate, 4);
		}
		void TearDown() override
		{
			WithRec([] { return Hook::Disarm(); });
			EmuConfig.Cpu.Recompiler.EnableEE = m_ee;
		}

		template <typename F>
		static bool WithRec(F&& f)
		{
			R5900cpu* const cpu = Cpu;
			Cpu = &recCpu;
			const bool r = f();
			Cpu = cpu;
			return r;
		}

		// The pre-state of a run. sp needn't point anywhere: nothing loads from it.
		void Seed()
		{
			for (u32 r = 1; r < 31; r++)
				h.SetGpr128(r, 0x1111111100000000ull * (r & 7) + 0x1000 * r, 0xABCD000000000000ull + r);
			for (u32 r = 0; r < 32; r++)
				h.SetFpr(r, 1.5f + static_cast<float>(r));
			h.SetGpr64(reg::s8, kLook);
			h.SetHi64(0x123456789ABCDEFull);
			h.SetLo64(0xFEDCBA987654321ull);
			SetLook(0.0f, 0.25f, 2.0f);
		}
		void SetLook(float x, float y, float z)
		{
			h.WriteU32(kLook, std::bit_cast<u32>(x));
			h.WriteU32(kLook + 4, std::bit_cast<u32>(y));
			h.WriteU32(kLook + 8, std::bit_cast<u32>(z));
		}
		float Look(int i) { return std::bit_cast<float>(h.ReadU32(kLook + 4 * i)); }

		static Hook::Spec SpecAt(u32 pc)
		{
			Hook::Spec s;
			s.pc = pc;
			s.expect_op = kHookOp;
			s.target_reg = reg::s8;
			s.yaw_sign = 1.0f;
			s.gates[0] = {kGate, 4, 4, false};
			return s;
		}
		static bool Arm(u32 pc, float yaw = kQuarter)
		{
			const char* why = "";
			const bool ok = WithRec([&] { return Hook::Arm(SpecAt(pc), &why); });
			if (ok)
				Hook::SetHead({yaw, 0.0f, 7, true});
			return ok;
		}
		void ExpectTurned()
		{
			EXPECT_NEAR(Look(0), 2.0f, 1e-3f);
			EXPECT_EQ(Look(1), 0.25f);
			EXPECT_NEAR(Look(2), 0.0f, 1e-3f);
		}

		EeRecTestHarness h;
		bool m_ee = false;
	};

	// Every pinned register changed right before the hook, and all of them read after it.
	std::vector<u32> PinProgram()
	{
		std::vector<u32> p;
		for (const u32 r : kPins)
			p.push_back(DADDIU(r, r, 0x11));
		p.push_back(ADD_S(3, 1, 2));
		p.push_back(kHookOp);
		p.push_back(ADD_S(4, 3, 2));
		u32 out = reg::t0;
		for (const u32 r : kPins)
			p.push_back(DADDIU(out++, r, 1));
		return p;
	}
	constexpr u32 kPinHook = kPc + 4 * 9;
} // namespace

TEST_F(EeRecExecHook, RegistersAreTheSameWithTheHookAndWithout)
{
	h.LoadProgram(PinProgram());
	h.RunJitNoDiff();
	u64 lo[32], hi[32];
	u32 fpr[32];
	for (u32 r = 0; r < 32; r++)
	{
		lo[r] = h.GetGpr64Jit(r);
		hi[r] = h.GetGprUpper64Jit(r);
		fpr[r] = h.GetFprBitsJit(r);
	}
	const u64 whole_hi = h.GetHi64Jit(), whole_lo = h.GetLo64Jit();
	EXPECT_EQ(lo[reg::t0], 0x1111111100000000ull * 5 + 0x1000 * 29 + 0x12); // the program did what it says

	Seed();
	// The block above is compiled and goes over the hook's address: arming has to drop it.
	ASSERT_TRUE(Arm(kPinHook));
	h.RunJitNoDiff(EeRecTestHarness::RunMode::PreserveCache);
	EXPECT_EQ(Hook::Hits(), 1u);
	EXPECT_EQ(Hook::LastVisit().count, 1u);
	EXPECT_EQ(Hook::LastVisit().head.serial, 7u);
	ExpectTurned();
	for (u32 r = 0; r < 32; r++)
	{
		EXPECT_EQ(h.GetGpr64Jit(r), lo[r]) << "GPR " << r;
		EXPECT_EQ(h.GetGprUpper64Jit(r), hi[r]) << "GPR upper " << r;
		EXPECT_EQ(h.GetFprBitsJit(r), fpr[r]) << "FPR " << r;
	}
	EXPECT_EQ(h.GetHi64Jit(), whole_hi);
	EXPECT_EQ(h.GetLo64Jit(), whole_lo);
	h.ExpectBlockLinked(kPc, kPinHook); // the block before runs into it without the dispatcher
}

TEST_F(EeRecExecHook, RunsOnceEachTimeAndNotAfterDisarm)
{
	h.LoadProgram(PinProgram());
	ASSERT_TRUE(Arm(kPinHook));
	for (u64 i = 1; i <= 3; i++)
	{
		Seed();
		h.RunJitNoDiff(EeRecTestHarness::RunMode::PreserveCache);
		EXPECT_EQ(Hook::Hits(), i);
		ExpectTurned();
	}
	EXPECT_TRUE(WithRec([] { return Hook::Disarm(); }));
	EXPECT_FALSE(WithRec([] { return Hook::Disarm(); }));
	Seed();
	h.RunJitNoDiff(EeRecTestHarness::RunMode::PreserveCache);
	EXPECT_EQ(Hook::Hits(), 3u);
	EXPECT_EQ(Look(0), 0.0f);
	EXPECT_EQ(Look(2), 2.0f);
	Seed();
	h.Run(); // and the block is the interpreter's again
}

TEST_F(EeRecExecHook, HookOnTheFirstInstruction)
{
	h.LoadProgram({kHookOp, DADDIU(reg::t0, reg::v0, 1)});
	ASSERT_TRUE(Arm(kPc));
	h.RunJitNoDiff();
	EXPECT_EQ(Hook::Hits(), 1u);
	ExpectTurned();
	EXPECT_EQ(h.GetGprJit(reg::t0), 0x1000u * 29 + 0x91);
}

TEST_F(EeRecExecHook, LoopToTheHookRunsItEachTime)
{
	// A loop to its own start keeps registers on the host's side: the hook's must not.
	h.LoadProgram({
		ADDIU(reg::t0, reg::zero, 5),
		kHookOp,
		ADDIU(reg::t0, reg::t0, -1),
		DADDIU(reg::a0, reg::a0, 3),
		DADDIU(reg::t1, reg::t1, 2),
		BNE(reg::t0, reg::zero, -5),
		NOP,
	});
	ASSERT_TRUE(Arm(kPc + 4));
	h.RunJitNoDiff();
	EXPECT_EQ(Hook::Hits(), 5u);
	EXPECT_EQ(Hook::LastVisit().count, 5u);
	EXPECT_EQ(h.GetGprJit(reg::t0), 0u);
	EXPECT_EQ(h.GetGprJit(reg::a0), 0x1000u * 4 + 15);
	EXPECT_EQ(h.GetGprJit(reg::t1), 0x1000u * 9 + 10);
	ExpectTurned(); // five quarter turns are one
}

TEST_F(EeRecExecHook, AfterABranchTheBlockGoesOnPast)
{
	// A forward branch doesn't end a block here: the hook after it still gets one, whether the branch is taken or not.
	for (const u32 taken : {0u, 1u})
	{
		Seed();
		h.LoadProgram({
			BNE(reg::t0, reg::zero, 3),
			DADDIU(reg::a1, reg::a1, 1),
			kHookOp,
			DADDIU(reg::t1, reg::zero, 1),
			DADDIU(reg::t2, reg::a1, 1),
		});
		h.SetGpr64(reg::t0, taken);
		h.SetGpr64(reg::t1, 0);
		ASSERT_TRUE(Arm(kPc + 8));
		h.RunJitNoDiff();
		EXPECT_EQ(Hook::Hits(), taken ? 0u : 1u);
		EXPECT_EQ(h.GetGprJit(reg::t1), taken ? 0u : 1u);
		EXPECT_EQ(h.GetGprJit(reg::t2), 0x1000u * 5 + 2);
		EXPECT_TRUE(WithRec([] { return Hook::Disarm(); }));
	}
}

TEST_F(EeRecExecHook, PageWithACheckOnEntryRunsItOnce)
{
	// Page 0x81: each entry compares the code with what was compiled (ee_rec_smc_manual_tests).
	constexpr u32 at = 0x00081000;
	h.WriteU32(at, kHookOp);
	h.WriteU32(at + 4, ADDIU(reg::t1, reg::zero, 1));
	h.WriteU32(at + 8, JR(reg::ra));
	h.WriteU32(at + 12, NOP);
	h.LoadProgram({OR(reg::t0, reg::ra, reg::zero), JAL(at), NOP, OR(reg::ra, reg::t0, reg::zero)});
	ASSERT_TRUE(Arm(at));
	h.RunJitNoDiff();
	EXPECT_EQ(Hook::Hits(), 1u);
	ExpectTurned();
	// The code behind the hook changes unseen: that entry compiles again, and the hook still runs once.
	*(u32*)PSM(at + 4) = ADDIU(reg::t1, reg::zero, 2);
	Seed();
	h.RunJitNoDiff(EeRecTestHarness::RunMode::PreserveCache);
	EXPECT_EQ(Hook::Hits(), 2u);
	EXPECT_EQ(h.GetGprJit(reg::t1), 2u);
	ExpectTurned();
}

TEST_F(EeRecExecHook, OnlyWithItsConditionAndAHead)
{
	h.LoadProgram(PinProgram());
	ASSERT_TRUE(Arm(kPinHook));
	h.WriteU32(kGate, 3); // not the first-person camera
	h.RunJitNoDiff(EeRecTestHarness::RunMode::PreserveCache);
	EXPECT_EQ(Hook::Hits(), 1u);
	EXPECT_EQ(Hook::LastVisit().count, 0u);
	EXPECT_EQ(Look(2), 2.0f);

	h.WriteU32(kGate, 4);
	Hook::SetHead({kQuarter, 0.0f, 8, false});
	Seed();
	h.RunJitNoDiff(EeRecTestHarness::RunMode::PreserveCache);
	EXPECT_EQ(Hook::LastVisit().count, 0u);
	EXPECT_EQ(Look(2), 2.0f);

	// A register that points nowhere is left alone.
	Hook::SetHead({kQuarter, 0.0f, 9, true});
	Seed();
	h.SetGpr64(reg::s8, 0xFFFFFFF0u);
	h.RunJitNoDiff(EeRecTestHarness::RunMode::PreserveCache);
	EXPECT_EQ(Hook::Hits(), 3u);
	EXPECT_EQ(Hook::LastVisit().count, 0u);
}

TEST_F(EeRecExecHook, RefusesWhatIsNotTheHook)
{
	h.LoadProgram({JAL(kPc + 16), kHookOp, NOP, NOP, NOP});
	EXPECT_FALSE(Arm(kPc + 4)); // a delay slot
	EXPECT_FALSE(Arm(kPc + 8)); // another instruction
	EXPECT_FALSE(Arm(0));
	EXPECT_FALSE(Arm(kPc + 2));
	EXPECT_FALSE(Arm(Ps2MemSize::ExposedRam));
	EXPECT_FALSE(Hook::Armed());

	// Another game's code at an armed address: no hook in it.
	h.LoadProgram(PinProgram());
	ASSERT_TRUE(Arm(kPinHook));
	h.WriteU32(kPinHook, ADDIU(reg::v0, reg::sp, 0x94));
	h.RunJitNoDiff();
	EXPECT_EQ(Hook::Hits(), 0u);
	EXPECT_EQ(Look(2), 2.0f);

	EmuConfig.Cpu.Recompiler.EnableEE = false;
	EXPECT_FALSE(Hook::Supported());
}
