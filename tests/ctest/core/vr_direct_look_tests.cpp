// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// PSXR: a directLook profile without a game: the turn, its limit and sign, the shipped ESPN NFL 2K5 profile as parsed,
// and the lens held in first person and handed back.

#include "VR/CameraDriver.h"
#include "VR/ExecHook.h"
#include "VR/LensLever.h"
#include "VR/VRProfileDB.h"
#include "VR/Vu1Patch.h"

#include "Config.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <gtest/gtest.h>
#include <limits>
#include <map>

using namespace VR;

namespace
{
	constexpr float kDeg = 3.14159265f / 180.0f;

	class FakeRam final : public MemoryInterface
	{
	public:
		std::map<u32, u32> words;
		int writes = 0;

		float F(u32 a) { return std::bit_cast<float>(words[a]); }
		void F(u32 a, float v) { words[a] = std::bit_cast<u32>(v); }

		u8 Read8(u32 a, bool* ok) override { return static_cast<u8>(Read32(a & ~3u, ok) >> (8 * (a & 3))); }
		u16 Read16(u32 a, bool* ok) override { return static_cast<u16>(Read32(a & ~3u, ok) >> (8 * (a & 2))); }
		u32 Read32(u32 a, bool* ok) override
		{
			if (ok)
				*ok = true;
			return words[a];
		}
		u64 Read64(u32 a, bool* ok) override { return Read32(a, ok) | (static_cast<u64>(Read32(a + 4, ok)) << 32); }
		u128 Read128(u32 a, bool* ok) override
		{
			u128 v;
			v.lo = Read64(a, ok);
			v.hi = Read64(a + 8, ok);
			return v;
		}
		bool ReadBytes(u32 a, void* dest, u32 size) override
		{
			for (u32 i = 0; i < size; i++)
				static_cast<u8*>(dest)[i] = Read8(a + i, nullptr);
			return true;
		}
		bool Write8(u32, u8) override { return false; }
		bool Write16(u32, u16) override { return false; }
		bool Write32(u32 a, u32 v) override
		{
			words[a] = v;
			writes++;
			return true;
		}
		bool Write64(u32, u64) override { return false; }
		bool Write128(u32, u128) override { return false; }
		bool WriteBytes(u32 a, const void* src, u32 size) override
		{
			if (size != 4)
				return false;
			u32 v;
			std::memcpy(&v, src, 4);
			return Write32(a, v);
		}
		bool CompareBytes(u32, const void*, u32) override { return false; }
	};

	class DirectLookProfile : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			m_resources = EmuFolders::Resources;
			m_data = EmuFolders::DataRoot;
			EmuFolders::Resources = PSXR_SOURCE_RESOURCES;
			EmuFolders::DataRoot = "/nonexistent";
			ProfileDB::Reset();
		}
		void TearDown() override
		{
			EmuFolders::Resources = m_resources;
			EmuFolders::DataRoot = m_data;
			ProfileDB::Reset();
		}
		static const ProfileDB::CameraProfile& Nfl()
		{
			const ProfileDB::Profile* p = ProfileDB::Lookup("SLUS-20919", 0x42F9D5AF);
			return p->camera.value();
		}
		std::string m_resources, m_data;
	};
} // namespace

TEST(DirectLookMath, TurnsAboutTheVerticalAndKeepsTheRest)
{
	const float eye[3] = {};
	for (const float deg : {-80.0f, -33.0f, -1.0f, 1.0f, 45.0f, 80.0f})
	{
		float v[3] = {0.3f, -0.4f, 1.7f};
		const float h = std::hypot(v[0], v[2]), before = std::atan2(v[0], v[2]);
		ASSERT_TRUE(ExecHook::AimLookAt(eye, v, deg * kDeg, 0.0f));
		EXPECT_EQ(v[1], -0.4f);
		EXPECT_NEAR(std::hypot(v[0], v[2]), h, 1e-5f);
		EXPECT_NEAR(std::atan2(v[0], v[2]) - before, deg * kDeg, 1e-5f);
		ASSERT_TRUE(ExecHook::AimLookAt(eye, v, -deg * kDeg, 0.0f));
		EXPECT_NEAR(v[0], 0.3f, 1e-5f);
		EXPECT_NEAR(v[2], 1.7f, 1e-5f);
	}
	// About a point, and with pitch: the distance stays, and never over the top.
	const float at[3] = {10, 5, -3};
	float t[3] = {10, 5, -1};
	ASSERT_TRUE(ExecHook::AimLookAt(at, t, 90 * kDeg, 200 * kDeg));
	EXPECT_NEAR(std::hypot(t[0] - at[0], t[1] - at[1], t[2] - at[2]), 2.0f, 1e-4f);
	EXPECT_NEAR(std::asin((t[1] - at[1]) / 2.0f), 89 * kDeg, 1e-3f);
}

TEST(DirectLookMath, NothingToTurnIsLeftAlone)
{
	const float eye[3] = {};
	const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
	const float bad[][3] = {{0, 0, 0}, {0, 1, 0}, {nan, 0, 1}, {0, inf, 1}};
	for (const auto& b : bad)
	{
		float v[3] = {b[0], b[1], b[2]};
		EXPECT_FALSE(ExecHook::AimLookAt(eye, v, 0.5f, 0.0f));
		EXPECT_EQ(std::memcmp(v, b, sizeof(v)), 0);
	}
	float v[3] = {0.1f, 0.2f, 0.3f};
	const float same[3] = {0.1f, 0.2f, 0.3f};
	EXPECT_FALSE(ExecHook::AimLookAt(eye, v, nan, 0.0f));
	EXPECT_TRUE(ExecHook::AimLookAt(eye, v, 0.0f, 0.0f));
	EXPECT_EQ(std::memcmp(v, same, sizeof(v)), 0);
}

TEST(DirectLookMath, Gates)
{
	EXPECT_TRUE(ExecHook::GateHolds({0, 4, 4, false}, 4));
	EXPECT_FALSE(ExecHook::GateHolds({0, 4, 4, false}, 0x104));
	EXPECT_TRUE(ExecHook::GateHolds({0, 4, 1, false}, 0x104));
	EXPECT_FALSE(ExecHook::GateHolds({0, 4, 2, true}, 0x10004));
	EXPECT_FALSE(ExecHook::HasDelaySlot(0x27A20090));
	for (const u32 op : {0x0C000000u, 0x03E00008u, 0x14400003u, 0x04110001u, 0x45000001u, 0x50400001u})
		EXPECT_TRUE(ExecHook::HasDelaySlot(op)) << std::hex << op;
}

TEST_F(DirectLookProfile, Nfl2k5AsShipped)
{
	EXPECT_EQ(ProfileDB::Lookup("SLUS-20919", 0x12345678), nullptr);
	ASSERT_NE(ProfileDB::Lookup("SLUS-20919", 0xC0272027), nullptr);
	ASSERT_NE(ProfileDB::Lookup("SLUS-20919", 0x42F9D5AF), nullptr);
	const ProfileDB::CameraProfile& cam = Nfl();
	EXPECT_TRUE(cam.Drivable());
	ASSERT_TRUE(cam.direct_look.has_value());
	const ProfileDB::CameraDirectLook& dl = cam.direct_look.value();
	EXPECT_EQ(dl.hook_address, 0x001EA2C8u);
	EXPECT_EQ(dl.expect, 0x27A20090u);
	EXPECT_EQ(dl.reg, 30);
	EXPECT_EQ(dl.eye_reg, 0);
	EXPECT_TRUE(dl.carry_yaw);
	EXPECT_TRUE(dl.carry_pitch);
	EXPECT_EQ(dl.yaw_sign, 1.0f);
	EXPECT_EQ(dl.max_yaw_deg, 180.0f);
	EXPECT_EQ(dl.max_pitch_deg, 85.0f);
	EXPECT_EQ(dl.frame_age, 4u);
	EXPECT_EQ(dl.hud_stay, 0x0846001Eu); // 30, 0, 70, 8
	EXPECT_EQ(dl.hud_markers, 0x4010u); // 16 to 64
	ASSERT_EQ(dl.when.size(), 1u);
	EXPECT_EQ(dl.when[0].ee_address, 0x00B2EE30u);
	EXPECT_EQ(dl.when[0].equals, 4u);
	EXPECT_EQ(dl.when[0].width, 4);
	ASSERT_TRUE(cam.lens.has_value());
	EXPECT_EQ(cam.lens->invtan_address, 0x00B2ECB0u);
	ASSERT_TRUE(cam.lens_lever.has_value());
	EXPECT_EQ(cam.lens_lever->address, 0x00B2EE50u);
	ASSERT_EQ(cam.lens_lever->pairs.size(), 3u);
	EXPECT_NEAR(cam.lens_lever->k, 17.5f, 0.3f);
	EXPECT_EQ(cam.not_ported, std::vector<std::string>{"padLook"});
}

TEST_F(DirectLookProfile, HeadLooksAllAroundWithinTheLimits)
{
	ProfileDB::CameraDirectLook dl = Nfl().direct_look.value();
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 3.1f, 0.4f).yaw_rad, 3.1f, 1e-6f);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, 0.4f).pitch_rad, 0.4f, 1e-6f);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, 1.57f).pitch_rad, 85 * kDeg, 1e-5f);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, -1.57f).pitch_rad, -85 * kDeg, 1e-5f);
	// Yaw alone, as the profile was first.
	dl.carry_pitch = false;
	dl.max_yaw_deg = 80.0f;
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 0.5f, 0.4f).yaw_rad, 0.5f, 1e-6f);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, 3.0f, 0.4f).yaw_rad, 80 * kDeg, 1e-5f);
	EXPECT_NEAR(CameraDriver::PlanLook(dl, -3.0f, 0.4f).yaw_rad, -80 * kDeg, 1e-5f);
	EXPECT_EQ(CameraDriver::PlanLook(dl, 0.5f, 0.4f).pitch_rad, 0.0f);
	EXPECT_EQ(CameraDriver::PlanLook(dl, std::nanf(""), 0.0f).yaw_rad, 0.0f);
}

TEST_F(DirectLookProfile, LensFlareIsLeftOut)
{
	const ProfileDB::CameraProfile& cam = Nfl();
	ASSERT_EQ(cam.guards.size(), 1u);
	EXPECT_EQ(cam.guards[0].ee_address, 0x0019738Cu);
	EXPECT_EQ(cam.guards[0].equals, 0x0260302Du);
	ASSERT_EQ(cam.silence.size(), 1u);
	EXPECT_EQ(cam.silence[0].ee_address, 0x00197388u);
	EXPECT_EQ(cam.silence[0].value_on, 0u);
	EXPECT_EQ(cam.silence[0].value_off, 0x0C06596Cu);
}

TEST_F(DirectLookProfile, ScoreBugIsShownInFirstPersonOnly)
{
	const ProfileDB::CameraDirectLook& dl = Nfl().direct_look.value();
	ASSERT_EQ(dl.show_address, 0x0030BA90u);
	FakeRam ram;
	ram.words[dl.show_address] = 0x10400130;
	EXPECT_FALSE(CameraDriver::ShowHud(dl, false, ram));
	EXPECT_TRUE(CameraDriver::ShowHud(dl, true, ram));
	EXPECT_EQ(ram.words[dl.show_address], 0u);
	EXPECT_FALSE(CameraDriver::ShowHud(dl, true, ram)); // once, not each vsync
	EXPECT_TRUE(CameraDriver::ShowHud(dl, false, ram));
	EXPECT_EQ(ram.words[dl.show_address], 0x10400130u);
	// Other code there: left alone.
	ram.words[dl.show_address] = 0x27BD0010;
	EXPECT_FALSE(CameraDriver::ShowHud(dl, true, ram));
	EXPECT_FALSE(CameraDriver::ShowHud(dl, false, ram));
	EXPECT_EQ(ram.words[dl.show_address], 0x27BD0010u);
	EXPECT_FALSE(CameraDriver::ShowHud({}, true, ram));
}

TEST_F(DirectLookProfile, LensIsHeldInFirstPersonAndHandedBack)
{
	const ProfileDB::LensLever& lever = Nfl().lens_lever.value();
	constexpr u32 scene = 0x00B2EE30;
	FakeRam ram;
	LensHold hold;
	ram.F(lever.address, 21.0f);
	ram.words[scene] = 0;
	for (int i = 0; i < 10; i++)
		EXPECT_FALSE(hold.Step(lever, 1.0f, ram));
	EXPECT_EQ(ram.writes, 0); // any other camera: nothing written

	ram.words[scene] = 4;
	for (u32 i = 1; i < LensHold::kDebounceVsyncs; i++)
		EXPECT_FALSE(hold.Step(lever, 1.0f, ram));
	EXPECT_EQ(ram.F(lever.address), 21.0f);
	EXPECT_TRUE(hold.Step(lever, 1.0f, ram));
	EXPECT_NEAR(ram.F(lever.address), lever.k, 1e-4f); // tan 1: 90 degrees

	// A save state holds the game's own.
	hold.BeforeSave(ram);
	EXPECT_EQ(ram.F(lever.address), 21.0f);
	hold.AfterSave(ram);
	EXPECT_NEAR(ram.F(lever.address), lever.k, 1e-4f);

	// Beyond what was measured: the widest that was.
	EXPECT_TRUE(hold.Step(lever, 5.0f, ram));
	EXPECT_NEAR(ram.F(lever.address), 12.6f, 1e-4f);

	// The game writes its own meanwhile: that one goes back.
	ram.F(lever.address, 24.0f);
	EXPECT_TRUE(hold.Step(lever, 1.0f, ram));
	ram.words[scene] = 1;
	for (u32 i = 0; i < LensHold::kDebounceVsyncs; i++)
		hold.Step(lever, 1.0f, ram);
	EXPECT_FALSE(hold.Held());
	EXPECT_EQ(ram.F(lever.address), 24.0f);

	// Immersive off in first person: at once. What the game wrote last is never written over.
	ram.words[scene] = 4;
	for (u32 i = 0; i < LensHold::kDebounceVsyncs; i++)
		hold.Step(lever, 1.0f, ram);
	EXPECT_TRUE(hold.Release(ram));
	EXPECT_EQ(ram.F(lever.address), 24.0f);
	EXPECT_FALSE(hold.Release(ram));

	// No headset view known: the game keeps its lens.
	hold.Forget();
	for (int i = 0; i < 6; i++)
		EXPECT_FALSE(hold.Step(lever, 0.0f, ram));
	EXPECT_EQ(ram.F(lever.address), 24.0f);
}

// ---- NASCAR Thunder 2004: the cockpit alone follows the head (camera.follow), with code beside VU1's programs. ----

TEST_F(DirectLookProfile, NascarFollowsInTheCockpitOnly)
{
	const ProfileDB::Profile* p = ProfileDB::Lookup("SLUS-20824", 0x612542D0);
	ASSERT_TRUE(p && p->camera.has_value());
	const ProfileDB::CameraProfile& cam = p->camera.value();
	ASSERT_TRUE(cam.follow.has_value());
	EXPECT_EQ(cam.follow->counter_address, 0x000F1240u);
	EXPECT_EQ(cam.follow->frame_age, 4u);
	EXPECT_TRUE(cam.follow->hud_all);
	EXPECT_TRUE(cam.follow->has_mirror);
	EXPECT_EQ(cam.follow->mirror.screen[2], 411.0f);
	EXPECT_GT(cam.follow->mirror.width, cam.follow->mirror.height);
	ASSERT_EQ(cam.follow->hud_trims.size(), 9u);
	EXPECT_TRUE(cam.follow->hud_trims[0].stays);
	EXPECT_EQ(cam.follow->hud_trims[0].move[1], -247.0f);
	EXPECT_FALSE(cam.follow->hud_trims[1].stays);
	EXPECT_EQ(cam.follow->hud_trims[4].z[1], 3309517.0f);
	ASSERT_TRUE(cam.follow->steer.has_value());
	EXPECT_EQ(cam.follow->steer.value(), (VR::StickCurve{0.22f, 3.0f, 1.5f}));
	ASSERT_EQ(cam.follow->when.size(), 2u);
	EXPECT_TRUE(cam.follow->when[0].is_chain);
	EXPECT_EQ(cam.follow->when[0].pointer_addr, 0x0040011Cu);
	EXPECT_EQ(cam.follow->when[0].offset, 0x9C);
	ASSERT_EQ(cam.matrix_writes.size(), 1u);
	EXPECT_EQ(cam.matrix_writes[0].when, cam.follow->when);
	EXPECT_EQ(cam.guards.size(), 7u);
	EXPECT_EQ(cam.silence.size(), 855u);
	ASSERT_EQ(cam.vu1.size(), 2u);
	EXPECT_EQ(cam.vu1[0].code.micro, 0x3738u);
	EXPECT_EQ(cam.vu1[0].match.size(), 12u);
	EXPECT_EQ(cam.vu1[1].code.micro, 0x3C10u);
	// 55 degrees up and down is 69.53 across in a 4:3 picture; a wider view than was measured stays at the widest.
	ASSERT_TRUE(cam.lens_lever.has_value());
	EXPECT_NEAR(LensConstant(cam.lens_lever.value(), std::tan(69.53f * 0.5f * kDeg)), 55.0f, 0.1f);
	EXPECT_EQ(LensConstant(cam.lens_lever.value(), 5.0f), 80.0f);
	ASSERT_TRUE(cam.lens.has_value());
	EXPECT_NEAR(cam.lens->aspect, 0.75f, 1e-6f);
	EXPECT_EQ(LensConstant(cam.lens_lever.value(), 0.1f), 40.0f);
}

// ---- Pieces of the HUD left out or moved (HudTrim.h), and a game's steering curve undone (StickCurve.h). ----

TEST_F(DirectLookProfile, NascarKeepsPositionLapAndFuel)
{
	const std::vector<VR::HudTrim>& t = ProfileDB::Lookup("SLUS-20824", 0x612542D0)->camera->follow->hud_trims;
	const auto at = [&](float x, float y, float z) { return VR::FindHudTrim(t.data(), static_cast<u32>(t.size()), x, y, z, z); };
	EXPECT_EQ(at(120.0f, 40.0f, 30855.0f), nullptr); // position and lap
	EXPECT_EQ(at(320.0f, 98.0f, 30855.0f), nullptr); // a message
	ASSERT_NE(at(120.0f, 333.0f, 30855.0f), nullptr); // fuel
	EXPECT_TRUE(at(120.0f, 333.0f, 30855.0f)->stays);
	for (const float y : {280.0f, 314.0f, 353.0f, 385.0f, 414.0f}) // speed, rpm, gear, draft, the cars round him
	{
		ASSERT_NE(at(120.0f, y, 30855.0f), nullptr);
		EXPECT_FALSE(at(120.0f, y, 30855.0f)->stays);
	}
	ASSERT_NE(at(500.0f, 380.0f, 30855.0f), nullptr); // lap times
	ASSERT_NE(at(531.0f, 76.0f, 3309517.0f), nullptr); // the map
	EXPECT_EQ(at(531.0f, 76.0f, 1271.0f), nullptr); // the world behind it
	EXPECT_NE(at(576.0f, 84.0f, 30855.0f), nullptr); // the car's damage
	EXPECT_NE(at(511.0f, 299.0f, 30855.0f), nullptr); // a rival's card
	EXPECT_NE(at(300.0f, 385.0f, 30855.0f), nullptr); // the last lap's time
	const auto early = [&](float z) { return VR::FindHudTrim(t.data(), static_cast<u32>(t.size()), 374.0f, 89.0f, z, z, false); };
	EXPECT_NE(early(65535.0f), nullptr); // the sun's glare, before the world
	EXPECT_EQ(early(30855.0f), nullptr);
	EXPECT_EQ(early(5.0f), nullptr); // the sky
}

TEST(StickCurve, TheGameSteersByTheCurveWanted)
{
	const VR::StickCurve c{0.22f, 3.0f, 1.5f};
	const auto game = [](float pad) { return std::pow(std::max((std::min(pad * 1.33f, 1.0f) - 0.22f) / 0.78f, 0.0f), 3.0f); };
	EXPECT_EQ(VR::BendStick(c, 0.0f, 1.33f), 0.0f);
	for (const float at : {0.05f, 0.25f, 0.5f, 0.75f, 1.0f})
		EXPECT_NEAR(game(VR::BendStick(c, at, 1.33f)), std::pow(at, 1.5f), 1e-3f);
	EXPECT_NEAR(VR::BendStick({}, 0.4f, 1.0f), 0.4f, 1e-6f); // a game with no curve
}

// ---- The rear view mirror hangs in the car (MirrorPlace.h). ----

TEST(MirrorPlace, StaysInTheCarAsTheHeadTurns)
{
	const VR::MirrorShape m{{0.0f, 1.0f, 4.0f}, 2.0f, 0.5f, 0.0f};
	std::array<VR::MirrorCorner, 4> c;
	ASSERT_TRUE(VR::PlaceMirror(m, {0.0f, 0.0f, 1.0f, 1.0f}, c));
	EXPECT_NEAR(c[0].x, -0.25f, 1e-5f); // top left, up is less
	EXPECT_NEAR(c[0].y, -0.3125f, 1e-5f);
	EXPECT_NEAR(c[3].x, 0.25f, 1e-5f);
	EXPECT_NEAR(c[3].y, -0.1875f, 1e-5f);
	// The head to the left: the mirror goes right. Up: it goes down.
	ASSERT_TRUE(VR::PlaceMirror(m, {20.0f * kDeg, 0.0f, 1.0f, 1.0f}, c));
	EXPECT_NEAR((c[0].x + c[1].x) * 0.5f, std::tan(20.0f * kDeg), 0.04f);
	ASSERT_TRUE(VR::PlaceMirror(m, {0.0f, 20.0f * kDeg, 1.0f, 1.0f}, c));
	EXPECT_GT(c[0].y, 0.0f);
	// Beside and behind the head there is none.
	EXPECT_FALSE(VR::PlaceMirror(m, {75.0f * kDeg, 0.0f, 1.0f, 1.0f}, c));
	EXPECT_FALSE(VR::PlaceMirror(m, {180.0f * kDeg, 0.0f, 1.0f, 1.0f}, c));
	// Turned, its right end is nearer.
	const VR::MirrorShape turned{{0.0f, 1.0f, 4.0f}, 2.0f, 0.5f, 20.0f};
	ASSERT_TRUE(VR::PlaceMirror(turned, {0.0f, 0.0f, 1.0f, 1.0f}, c));
	EXPECT_LT(c[1].ahead, c[0].ahead);
}

TEST(Vu1Patch, IsWrittenOnlyBesideTheProgramsItBelongsTo)
{
	std::vector<ProfileDB::CameraVu1Patch> list(1);
	list[0].code = {0x3F00, {1, 2, 3, 4}};
	list[0].match = {{0x0100, {5, 6}}, {0x3FF8, {7, 8}}};
	std::vector<u8> micro(Vu1Patch::kMicroBytes);
	Vu1Patch::Tracker t;
	EXPECT_TRUE(t.Due().empty());
	t.Start(&list, micro.data());
	EXPECT_TRUE(t.Due().empty());
	const u32 first[2] = {5, 6};
	t.Store(0x0100, first, 8);
	EXPECT_TRUE(t.Due().empty()); // half of them
	const u32 wraps[4] = {7, 8, 9, 10};
	t.Store(0x3FF8, wraps, 16); // over the end, to 0
	ASSERT_EQ(t.Due().size(), 1u);
	t.Commit(list[0]);
	EXPECT_TRUE(t.Due().empty());
	// The game's next upload over it: again.
	const u32 over[2] = {};
	t.Store(0x3F08, over, 8);
	EXPECT_EQ(t.Due().size(), 1u);
	t.Store(0x0100, over, 8); // other programs now
	EXPECT_TRUE(t.Due().empty());
	t.Stop();
	EXPECT_FALSE(t.Active());
}
