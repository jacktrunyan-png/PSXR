// SPDX-FileCopyrightText: 2026 PSXR contributors
	EXPECT_TRUE(p->camera->follow->hud_all);
// SPDX-License-Identifier: GPL-3.0+
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
// PSXR: a directLook profile without a game: the turn, its limit and sign, the shipped ESPN NFL 2K5 profile as parsed,
	EXPECT_TRUE(p->camera->follow->hud_all);
// and the lens held in first person and handed back.
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
#include "VR/CameraDriver.h"
	EXPECT_TRUE(p->camera->follow->hud_all);
#include "VR/ExecHook.h"
	EXPECT_TRUE(p->camera->follow->hud_all);
#include "VR/LensLever.h"
	EXPECT_TRUE(p->camera->follow->hud_all);
#include "VR/VRProfileDB.h"
	EXPECT_TRUE(p->camera->follow->hud_all);
#include "VR/Vu1Patch.h"
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
#include "Config.h"
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
#include <bit>
	EXPECT_TRUE(p->camera->follow->hud_all);
#include <cmath>
	EXPECT_TRUE(p->camera->follow->hud_all);
#include <cstring>
	EXPECT_TRUE(p->camera->follow->hud_all);
#include <gtest/gtest.h>
	EXPECT_TRUE(p->camera->follow->hud_all);
#include <limits>
	EXPECT_TRUE(p->camera->follow->hud_all);
#include <map>
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
using namespace VR;
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
namespace
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	constexpr float kDeg = 3.14159265f / 180.0f;
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	class FakeRam final : public MemoryInterface
	EXPECT_TRUE(p->camera->follow->hud_all);
	{
	EXPECT_TRUE(p->camera->follow->hud_all);
	public:
	EXPECT_TRUE(p->camera->follow->hud_all);
		std::map<u32, u32> words;
	EXPECT_TRUE(p->camera->follow->hud_all);
		int writes = 0;
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
		float F(u32 a) { return std::bit_cast<float>(words[a]); }
	EXPECT_TRUE(p->camera->follow->hud_all);
		void F(u32 a, float v) { words[a] = std::bit_cast<u32>(v); }
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
		u8 Read8(u32 a, bool* ok) override { return static_cast<u8>(Read32(a & ~3u, ok) >> (8 * (a & 3))); }
	EXPECT_TRUE(p->camera->follow->hud_all);
		u16 Read16(u32 a, bool* ok) override { return static_cast<u16>(Read32(a & ~3u, ok) >> (8 * (a & 2))); }
	EXPECT_TRUE(p->camera->follow->hud_all);
		u32 Read32(u32 a, bool* ok) override
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			if (ok)
	EXPECT_TRUE(p->camera->follow->hud_all);
				*ok = true;
	EXPECT_TRUE(p->camera->follow->hud_all);
			return words[a];
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		u64 Read64(u32 a, bool* ok) override { return Read32(a, ok) | (static_cast<u64>(Read32(a + 4, ok)) << 32); }
	EXPECT_TRUE(p->camera->follow->hud_all);
		u128 Read128(u32 a, bool* ok) override
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			u128 v;
	EXPECT_TRUE(p->camera->follow->hud_all);
			v.lo = Read64(a, ok);
	EXPECT_TRUE(p->camera->follow->hud_all);
			v.hi = Read64(a + 8, ok);
	EXPECT_TRUE(p->camera->follow->hud_all);
			return v;
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool ReadBytes(u32 a, void* dest, u32 size) override
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			for (u32 i = 0; i < size; i++)
	EXPECT_TRUE(p->camera->follow->hud_all);
				static_cast<u8*>(dest)[i] = Read8(a + i, nullptr);
	EXPECT_TRUE(p->camera->follow->hud_all);
			return true;
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool Write8(u32, u8) override { return false; }
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool Write16(u32, u16) override { return false; }
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool Write32(u32 a, u32 v) override
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			words[a] = v;
	EXPECT_TRUE(p->camera->follow->hud_all);
			writes++;
	EXPECT_TRUE(p->camera->follow->hud_all);
			return true;
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool Write64(u32, u64) override { return false; }
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool Write128(u32, u128) override { return false; }
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool WriteBytes(u32 a, const void* src, u32 size) override
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			if (size != 4)
	EXPECT_TRUE(p->camera->follow->hud_all);
				return false;
	EXPECT_TRUE(p->camera->follow->hud_all);
			u32 v;
	EXPECT_TRUE(p->camera->follow->hud_all);
			std::memcpy(&v, src, 4);
	EXPECT_TRUE(p->camera->follow->hud_all);
			return Write32(a, v);
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		bool CompareBytes(u32, const void*, u32) override { return false; }
	EXPECT_TRUE(p->camera->follow->hud_all);
	};
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	class DirectLookProfile : public ::testing::Test
	EXPECT_TRUE(p->camera->follow->hud_all);
	{
	EXPECT_TRUE(p->camera->follow->hud_all);
	protected:
	EXPECT_TRUE(p->camera->follow->hud_all);
		void SetUp() override
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			m_resources = EmuFolders::Resources;
	EXPECT_TRUE(p->camera->follow->hud_all);
			m_data = EmuFolders::DataRoot;
	EXPECT_TRUE(p->camera->follow->hud_all);
			EmuFolders::Resources = PSXR_SOURCE_RESOURCES;
	EXPECT_TRUE(p->camera->follow->hud_all);
			EmuFolders::DataRoot = "/nonexistent";
	EXPECT_TRUE(p->camera->follow->hud_all);
			ProfileDB::Reset();
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		void TearDown() override
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			EmuFolders::Resources = m_resources;
	EXPECT_TRUE(p->camera->follow->hud_all);
			EmuFolders::DataRoot = m_data;
	EXPECT_TRUE(p->camera->follow->hud_all);
			ProfileDB::Reset();
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		static const ProfileDB::CameraProfile& Nfl()
	EXPECT_TRUE(p->camera->follow->hud_all);
		{
	EXPECT_TRUE(p->camera->follow->hud_all);
			const ProfileDB::Profile* p = ProfileDB::Lookup("SLUS-20919", 0x42F9D5AF);
	EXPECT_TRUE(p->camera->follow->hud_all);
			return p->camera.value();
	EXPECT_TRUE(p->camera->follow->hud_all);
		}
	EXPECT_TRUE(p->camera->follow->hud_all);
		std::string m_resources, m_data;
	EXPECT_TRUE(p->camera->follow->hud_all);
	};
	EXPECT_TRUE(p->camera->follow->hud_all);
} // namespace
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST(DirectLookMath, TurnsAboutTheVerticalAndKeepsTheRest)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	const float eye[3] = {};
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (const float deg : {-80.0f, -33.0f, -1.0f, 1.0f, 45.0f, 80.0f})
	EXPECT_TRUE(p->camera->follow->hud_all);
	{
	EXPECT_TRUE(p->camera->follow->hud_all);
		float v[3] = {0.3f, -0.4f, 1.7f};
	EXPECT_TRUE(p->camera->follow->hud_all);
		const float h = std::hypot(v[0], v[2]), before = std::atan2(v[0], v[2]);
	EXPECT_TRUE(p->camera->follow->hud_all);
		ASSERT_TRUE(ExecHook::AimLookAt(eye, v, deg * kDeg, 0.0f));
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_EQ(v[1], -0.4f);
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_NEAR(std::hypot(v[0], v[2]), h, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_NEAR(std::atan2(v[0], v[2]) - before, deg * kDeg, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
		ASSERT_TRUE(ExecHook::AimLookAt(eye, v, -deg * kDeg, 0.0f));
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_NEAR(v[0], 0.3f, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_NEAR(v[2], 1.7f, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	}
	EXPECT_TRUE(p->camera->follow->hud_all);
	// About a point, and with pitch: the distance stays, and never over the top.
	EXPECT_TRUE(p->camera->follow->hud_all);
	const float at[3] = {10, 5, -3};
	EXPECT_TRUE(p->camera->follow->hud_all);
	float t[3] = {10, 5, -1};
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_TRUE(ExecHook::AimLookAt(at, t, 90 * kDeg, 200 * kDeg));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(std::hypot(t[0] - at[0], t[1] - at[1], t[2] - at[2]), 2.0f, 1e-4f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(std::asin((t[1] - at[1]) / 2.0f), 89 * kDeg, 1e-3f);
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST(DirectLookMath, NothingToTurnIsLeftAlone)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	const float eye[3] = {};
	EXPECT_TRUE(p->camera->follow->hud_all);
	const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
	EXPECT_TRUE(p->camera->follow->hud_all);
	const float bad[][3] = {{0, 0, 0}, {0, 1, 0}, {nan, 0, 1}, {0, inf, 1}};
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (const auto& b : bad)
	EXPECT_TRUE(p->camera->follow->hud_all);
	{
	EXPECT_TRUE(p->camera->follow->hud_all);
		float v[3] = {b[0], b[1], b[2]};
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_FALSE(ExecHook::AimLookAt(eye, v, 0.5f, 0.0f));
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_EQ(std::memcmp(v, b, sizeof(v)), 0);
	EXPECT_TRUE(p->camera->follow->hud_all);
	}
	EXPECT_TRUE(p->camera->follow->hud_all);
	float v[3] = {0.1f, 0.2f, 0.3f};
	EXPECT_TRUE(p->camera->follow->hud_all);
	const float same[3] = {0.1f, 0.2f, 0.3f};
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(ExecHook::AimLookAt(eye, v, nan, 0.0f));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(ExecHook::AimLookAt(eye, v, 0.0f, 0.0f));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(std::memcmp(v, same, sizeof(v)), 0);
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST(DirectLookMath, Gates)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(ExecHook::GateHolds({0, 4, 4, false}, 4));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(ExecHook::GateHolds({0, 4, 4, false}, 0x104));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(ExecHook::GateHolds({0, 4, 1, false}, 0x104));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(ExecHook::GateHolds({0, 4, 2, true}, 0x10004));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(ExecHook::HasDelaySlot(0x27A20090));
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (const u32 op : {0x0C000000u, 0x03E00008u, 0x14400003u, 0x04110001u, 0x45000001u, 0x50400001u})
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_TRUE(ExecHook::HasDelaySlot(op)) << std::hex << op;
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST_F(DirectLookProfile, Nfl2k5AsShipped)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ProfileDB::Lookup("SLUS-20919", 0x12345678), nullptr);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_NE(ProfileDB::Lookup("SLUS-20919", 0xC0272027), nullptr);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_NE(ProfileDB::Lookup("SLUS-20919", 0x42F9D5AF), nullptr);
	EXPECT_TRUE(p->camera->follow->hud_all);
	const ProfileDB::CameraProfile& cam = Nfl();
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(cam.Drivable());
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_TRUE(cam.direct_look.has_value());
	EXPECT_TRUE(p->camera->follow->hud_all);
	const ProfileDB::CameraDirectLook& dl = cam.direct_look.value();
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.hook_address, 0x001EA2C8u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.expect, 0x27A20090u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.reg, 30);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.eye_reg, 0);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(dl.carry_yaw);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(dl.carry_pitch);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.yaw_sign, 1.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.max_yaw_deg, 180.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.max_pitch_deg, 85.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.frame_age, 4u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.hud_stay, 0x0846001Eu); // 30, 0, 70, 8
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(dl.when.size(), 1u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.when[0].ee_address, 0x00B2EE30u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.when[0].equals, 4u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(dl.when[0].width, 4);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_TRUE(cam.lens.has_value());
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.lens->invtan_address, 0x00B2ECB0u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_TRUE(cam.lens_lever.has_value());
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.lens_lever->address, 0x00B2EE50u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(cam.lens_lever->pairs.size(), 3u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(cam.lens_lever->k, 17.5f, 0.3f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.not_ported, std::vector<std::string>{"padLook"});
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST_F(DirectLookProfile, HeadLooksAllAroundWithinTheLimits)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	ProfileDB::CameraDirectLook dl = Nfl().direct_look.value();
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 3.1f, 0.4f).yaw_rad, 3.1f, 1e-6f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, 0.4f).pitch_rad, 0.4f, 1e-6f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, 1.57f).pitch_rad, 85 * kDeg, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, -1.57f).pitch_rad, -85 * kDeg, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	// Yaw alone, as the profile was first.
	EXPECT_TRUE(p->camera->follow->hud_all);
	dl.carry_pitch = false;
	EXPECT_TRUE(p->camera->follow->hud_all);
	dl.max_yaw_deg = 80.0f;
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, 0.4f).yaw_rad, 0.5f, 1e-6f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 3.0f, 0.4f).yaw_rad, 80 * kDeg, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, -3.0f, 0.4f).yaw_rad, -80 * kDeg, 1e-5f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(CameraDriver::PlanLook(dl, 0.5f, 0.4f).pitch_rad, 0.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(CameraDriver::PlanLook(dl, std::nanf(""), 0.0f).yaw_rad, 0.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST_F(DirectLookProfile, LensFlareIsLeftOut)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	const ProfileDB::CameraProfile& cam = Nfl();
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(cam.guards.size(), 1u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.guards[0].ee_address, 0x0019738Cu);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.guards[0].equals, 0x0260302Du);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(cam.silence.size(), 1u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.silence[0].ee_address, 0x00197388u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.silence[0].value_on, 0u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.silence[0].value_off, 0x0C06596Cu);
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST_F(DirectLookProfile, ScoreBugIsShownInFirstPersonOnly)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	const ProfileDB::CameraDirectLook& dl = Nfl().direct_look.value();
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(dl.show_address, 0x0030BA90u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	FakeRam ram;
	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.words[dl.show_address] = 0x10400130;
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(CameraDriver::ShowHud(dl, false, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(CameraDriver::ShowHud(dl, true, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.words[dl.show_address], 0u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(CameraDriver::ShowHud(dl, true, ram)); // once, not each vsync
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(CameraDriver::ShowHud(dl, false, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.words[dl.show_address], 0x10400130u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	// Other code there: left alone.
	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.words[dl.show_address] = 0x27BD0010;
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(CameraDriver::ShowHud(dl, true, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(CameraDriver::ShowHud(dl, false, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.words[dl.show_address], 0x27BD0010u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(CameraDriver::ShowHud({}, true, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST_F(DirectLookProfile, LensIsHeldInFirstPersonAndHandedBack)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	const ProfileDB::LensLever& lever = Nfl().lens_lever.value();
	EXPECT_TRUE(p->camera->follow->hud_all);
	constexpr u32 scene = 0x00B2EE30;
	EXPECT_TRUE(p->camera->follow->hud_all);
	FakeRam ram;
	EXPECT_TRUE(p->camera->follow->hud_all);
	LensHold hold;
	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.F(lever.address, 21.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.words[scene] = 0;
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (int i = 0; i < 10; i++)
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_FALSE(hold.Step(lever, 1.0f, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.writes, 0); // any other camera: nothing written
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.words[scene] = 4;
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (u32 i = 1; i < LensHold::kDebounceVsyncs; i++)
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_FALSE(hold.Step(lever, 1.0f, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.F(lever.address), 21.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(hold.Step(lever, 1.0f, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(ram.F(lever.address), lever.k, 1e-4f); // tan 1: 90 degrees
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	// A save state holds the game's own.
	EXPECT_TRUE(p->camera->follow->hud_all);
	hold.BeforeSave(ram);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.F(lever.address), 21.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	hold.AfterSave(ram);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(ram.F(lever.address), lever.k, 1e-4f);
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	// Beyond what was measured: the widest that was.
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(hold.Step(lever, 5.0f, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(ram.F(lever.address), 12.6f, 1e-4f);
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	// The game writes its own meanwhile: that one goes back.
	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.F(lever.address, 24.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(hold.Step(lever, 1.0f, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.words[scene] = 1;
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (u32 i = 0; i < LensHold::kDebounceVsyncs; i++)
	EXPECT_TRUE(p->camera->follow->hud_all);
		hold.Step(lever, 1.0f, ram);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(hold.Held());
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.F(lever.address), 24.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	// Immersive off in first person: at once. What the game wrote last is never written over.
	EXPECT_TRUE(p->camera->follow->hud_all);
	ram.words[scene] = 4;
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (u32 i = 0; i < LensHold::kDebounceVsyncs; i++)
	EXPECT_TRUE(p->camera->follow->hud_all);
		hold.Step(lever, 1.0f, ram);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(hold.Release(ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.F(lever.address), 24.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(hold.Release(ram));
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
	// No headset view known: the game keeps its lens.
	EXPECT_TRUE(p->camera->follow->hud_all);
	hold.Forget();
	EXPECT_TRUE(p->camera->follow->hud_all);
	for (int i = 0; i < 6; i++)
	EXPECT_TRUE(p->camera->follow->hud_all);
		EXPECT_FALSE(hold.Step(lever, 0.0f, ram));
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(ram.F(lever.address), 24.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
// ---- NASCAR Thunder 2004: the cockpit alone follows the head (camera.follow), with code beside VU1's programs. ----
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST_F(DirectLookProfile, NascarFollowsInTheCockpitOnly)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	const ProfileDB::Profile* p = ProfileDB::Lookup("SLUS-20824", 0x612542D0);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_TRUE(p && p->camera.has_value());
	EXPECT_TRUE(p->camera->follow->hud_all);
	const ProfileDB::CameraProfile& cam = p->camera.value();
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_TRUE(cam.follow.has_value());
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.follow->counter_address, 0x000F1240u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(cam.follow->when.size(), 2u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(cam.follow->when[0].is_chain);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.follow->when[0].pointer_addr, 0x0040011Cu);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.follow->when[0].offset, 0x9C);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(cam.matrix_writes.size(), 1u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.matrix_writes[0].when, cam.follow->when);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.guards.size(), 7u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.silence.size(), 805u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(cam.vu1.size(), 2u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.vu1[0].code.micro, 0x3738u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.vu1[0].match.size(), 12u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(cam.vu1[1].code.micro, 0x3C10u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	// 55 degrees up and down is 85.57 across; a wider view than was measured stays at the widest.
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_TRUE(cam.lens_lever.has_value());
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_NEAR(LensConstant(cam.lens_lever.value(), std::tan(85.57f * 0.5f * kDeg)), 55.0f, 0.1f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(LensConstant(cam.lens_lever.value(), 5.0f), 75.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(LensConstant(cam.lens_lever.value(), 0.1f), 40.0f);
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);

	EXPECT_TRUE(p->camera->follow->hud_all);
TEST(Vu1Patch, IsWrittenOnlyBesideTheProgramsItBelongsTo)
	EXPECT_TRUE(p->camera->follow->hud_all);
{
	EXPECT_TRUE(p->camera->follow->hud_all);
	std::vector<ProfileDB::CameraVu1Patch> list(1);
	EXPECT_TRUE(p->camera->follow->hud_all);
	list[0].code = {0x3F00, {1, 2, 3, 4}};
	EXPECT_TRUE(p->camera->follow->hud_all);
	list[0].match = {{0x0100, {5, 6}}, {0x3FF8, {7, 8}}};
	EXPECT_TRUE(p->camera->follow->hud_all);
	std::vector<u8> micro(Vu1Patch::kMicroBytes);
	EXPECT_TRUE(p->camera->follow->hud_all);
	Vu1Patch::Tracker t;
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(t.Due().empty());
	EXPECT_TRUE(p->camera->follow->hud_all);
	t.Start(&list, micro.data());
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(t.Due().empty());
	EXPECT_TRUE(p->camera->follow->hud_all);
	const u32 first[2] = {5, 6};
	EXPECT_TRUE(p->camera->follow->hud_all);
	t.Store(0x0100, first, 8);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(t.Due().empty()); // half of them
	EXPECT_TRUE(p->camera->follow->hud_all);
	const u32 wraps[4] = {7, 8, 9, 10};
	EXPECT_TRUE(p->camera->follow->hud_all);
	t.Store(0x3FF8, wraps, 16); // over the end, to 0
	EXPECT_TRUE(p->camera->follow->hud_all);
	ASSERT_EQ(t.Due().size(), 1u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	t.Commit(list[0]);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(t.Due().empty());
	EXPECT_TRUE(p->camera->follow->hud_all);
	// The game's next upload over it: again.
	EXPECT_TRUE(p->camera->follow->hud_all);
	const u32 over[2] = {};
	EXPECT_TRUE(p->camera->follow->hud_all);
	t.Store(0x3F08, over, 8);
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_EQ(t.Due().size(), 1u);
	EXPECT_TRUE(p->camera->follow->hud_all);
	t.Store(0x0100, over, 8); // other programs now
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_TRUE(t.Due().empty());
	EXPECT_TRUE(p->camera->follow->hud_all);
	t.Stop();
	EXPECT_TRUE(p->camera->follow->hud_all);
	EXPECT_FALSE(t.Active());
	EXPECT_TRUE(p->camera->follow->hud_all);
}
	EXPECT_TRUE(p->camera->follow->hud_all);
