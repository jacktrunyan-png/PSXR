// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0

// PSXR: Grand Theft Auto: Vice City (SLUS-20552, 4.00) in first person: Tommy's eyes on foot and in the driver's seat,
// turned and moved with the head; the headset's controllers walk, drive and aim. Original code; the addresses are the
// game's own, found by watching it run.

#include "VR/GameDriver.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace VR::GameDriver::Games
{
	namespace
	{
		constexpr float kPi = 3.14159265f;
		constexpr float kStep = 1.0f / 60.0f; // vsync

		// ---- numbers ----

		struct V3
		{
			float x = 0, y = 0, z = 0;
		};
		V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
		V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
		V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
		V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
		float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
		float Length(V3 a) { return std::sqrt(Dot(a, a)); }
		V3 Unit(V3 a)
		{
			const float l = Length(a);
			return l > 1e-6f ? a * (1.0f / l) : V3{0, 1, 0};
		}
		bool Finite(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

		/// Three axes: right, forward, up.
		struct Basis
		{
			V3 r{1, 0, 0}, f{0, 1, 0}, u{0, 0, 1};
			V3 operator*(V3 v) const { return r * v.x + f * v.y + u * v.z; }
			V3 In(V3 v) const { return {Dot(v, r), Dot(v, f), Dot(v, u)}; }
		};
		Basis operator*(const Basis& a, const Basis& b) { return {a * b.r, a * b.f, a * b.u}; }

		/// Turned to the left about the vertical: 0 looks north.
		Basis Heading(float h)
		{
			const float c = std::cos(h), s = std::sin(h);
			return {{c, s, 0}, {-s, c, 0}, {0, 0, 1}};
		}
		float HeadingOf(V3 f) { return std::atan2(-f.x, f.y); }
		float Wrap(float a) { return std::remainder(a, 2.0f * kPi); }

		/// OpenXR's axes (right, up, back) to the game's (right, forward, up).
		V3 FromXr(const float* v) { return {v[0], -v[2], v[1]}; }
		Basis FromXrTurn(const float* q)
		{
			const float x = q[0], y = q[1], z = q[2], w = q[3];
			const float right[3] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
			const float up[3] = {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)};
			const float ahead[3] = {-2 * (x * z + w * y), -2 * (y * z - w * x), -(1 - 2 * (x * x + y * y))};
			return {FromXr(right), FromXr(ahead), FromXr(up)};
		}

		// ---- the game ----

		const Host* s_host = nullptr;

		template <typename T>
		T Get(uint32_t a)
		{
			T v{};
			if (a >= 0x1000 && a + sizeof(T) <= s_host->ram_size)
				std::memcpy(&v, s_host->ram + a, sizeof(T));
			return v;
		}
		template <typename T>
		void Put(uint32_t a, T v)
		{
			if (a >= 0x1000 && a + sizeof(T) <= s_host->ram_size)
				std::memcpy(s_host->ram + a, &v, sizeof(T));
		}
		Basis GetBasis(uint32_t a) { return {Get<V3>(a), Get<V3>(a + 0x10), Get<V3>(a + 0x20)}; }
		void PutBasis(uint32_t a, const Basis& b)
		{
			Put(a, b.r);
			Put(a + 0x10, b.f);
			Put(a + 0x20, b.u);
		}
		bool Pointer(uint32_t p) { return p >= 0x00100000 && p < s_host->ram_size && (p & 3) == 0; }

		void Log(const char* format, ...)
		{
			char text[400];
			va_list args;
			va_start(args, format);
			std::vsnprintf(text, sizeof(text), format, args);
			va_end(args);
			s_host->log(text);
		}
		float Setting(const char* key, float fallback) { return static_cast<float>(s_host->setting(key, fallback)); }

		constexpr uint32_t kCamera = 0x005BAF10; // right (negated), forward, up, place; 0x10 apart
		constexpr uint32_t kCameraHeading = kCamera + 0x158;
		constexpr uint32_t kActiveCam = kCamera + 0x6E;
		constexpr uint32_t kCamMode = 0x005BB0AC, kCamSize = 0x1CC;
		constexpr uint32_t kPlayer = 0x005D13C0;
		constexpr uint32_t kPedCar = 0x3BC, kPedInCar = 0x3C0;
		constexpr uint32_t kCast = 0x006CB3E0, kModels = 0x00610990; // a cutscene's figures; every model's description
		constexpr uint32_t kPedClump = 0x44, kPedState = 0x258, kPedHealth = 0x368, kPedGuns = 0x41C, kPedGunSlot = 0x518, kGunSize = 0x18;
		constexpr uint32_t kGunInfo = 0x004DFCA0, kGunInfoSize = 100; // its way of firing, range, rate, ...; muzzle at +0x28
		constexpr uint32_t kFireGun = 0x00158700; // (gun, who, muzzle)
		constexpr uint32_t kTakeSlot = 0x001B4980; // (ped, slot): the gun of that pocket into the hand
		constexpr uint32_t kDropModel = 0x001B4E90; // (ped, -1): nothing in the hand
		constexpr uint32_t kGlowDot = 0x002C3D50; // (id, r, g, b, a, place, picture, flare; size, seen from, ...)
		constexpr uint32_t kFlares[2] = {0x00443BD0, 0x00443C70}; // the first of the rings of light across the lens: 0 ends the list
		// From the game's global pointer:
		constexpr int32_t kGpTime = -0x101C, kGpPeds = -0x124C, kGpIgnore = -0xFCC;

		enum GunType : uint32_t
		{
			kChainsaw = 11,
			kGrenade = 12,
			kMolotov = 15,
			kColt = 17,
			kPython = 18,
			kShotgun = 19,
			kSpas = 20,
			kStubby = 21,
			kTec9 = 22,
			kM4 = 26,
			kRuger = 27,
			kSniper = 28,
			kLaserSniper = 29,
			kRocket = 30,
			kFlamer = 31,
			kM60 = 32,
			kMinigun = 33,
			kDetonator = 34,
			kPhotoCamera = 36,
		};
		bool HandGun(uint32_t type) { return (type >= kColt && type <= kRuger) || type == kM60 || type == kMinigun; }
		bool Thrown(uint32_t type) { return type >= kGrenade && type <= kMolotov; }
		bool Rifle(uint32_t type) { return type == kSniper || type == kLaserSniper; }
		/// Everything a pulled trigger fires from the hand; the rest is a fist or what one hits with.
		bool Ours(uint32_t type) { return HandGun(type) || Thrown(type) || Rifle(type) || type == kRocket || type == kFlamer || type == kDetonator; }
		bool LongGun(uint32_t type) { return (type >= kShotgun && type <= kStubby) || (type >= kM4 && type <= kMinigun); }
		bool Automatic(uint32_t type) { return (type >= kTec9 && type <= kRuger) || type == kM60 || type == kMinigun; }

		// Tommy's bones, by the skeleton's own numbers. Each has its long side along its first axis.
		enum Bone
		{
			kSpine = 3,
			kNeck = 4,
			kHead = 5,
			kRightCollar = 21,
			kRightArm = 22,
			kRightFore = 23,
			kRightHand = 24,
			kRightFingers = 25,
			kLeftCollar = 31,
			kLeftArm = 32,
			kLeftFore = 33,
			kLeftHand = 34,
			kLeftFingers = 35,
		};

		enum Hook
		{
			kSetFov,
			kNearPlane,
			kDrawPed,
			kPlayerThinks,
			kGlowSource, // which of the two screen buffers a texture is
			kBullet, // the line a bullet is about to be tested along
			kRocketMuzzle,
			kRocketTurn,
			kThrowSpeed,
			kFlame,
			kHudStart,
			kHudEnd,
			kDrawActor, // a cutscene's figure is about to be drawn
			kWideBars,
			kWanted, // a house is asked for because it's in view (development)
			kShown, // a finished picture goes on the display
		};

		// ---- what is going on ----

		enum class Scene
		{
			Flat, // the game's own camera, on the screen
			Foot,
			Car,
			Cut, // a cutscene, from Tommy's head
		};

		enum CallKind
		{
			kCallGun,
			kCallHit,
			kCallOther,
		};
		struct Call
		{
			uint32_t fn = 0;
			int kind = kCallOther;
			uint32_t a[8] = {};
			float f[4] = {};
		};

		/// Where a hand (or the end of what it holds) has been, one place a vsync.
		struct Trail
		{
			V3 at[12];
			uint32_t count = 0;
			void Add(V3 p) { at[count++ % 12] = p; }
			V3 Back(uint32_t n) const { return at[(count - 1 - n) % 12]; }
			/// Metres a second over the last `n` vsyncs, `ago` vsyncs back.
			V3 Speed(uint32_t n, uint32_t ago = 0) const
			{
				return count > n + ago ? (Back(ago) - Back(ago + n)) * (60.0f / static_cast<float>(n)) : V3{};
			}
		};

		struct State
		{
			Input in;
			Scene scene = Scene::Flat, scene_before = Scene::Flat;
			bool calibrated = false;
			V3 head_from;           // where the head was (OpenXR, metres) when it was put at Tommy's eyes
			float head_yaw_from = 0; // and which way it looked
			float heading = 0;      // on foot: where the room's front looks in the city
			uint32_t car = 0;
			V3 seat;
			bool seat_known = false;
			int seat_wait = 0;
			float turn = 0; // the right stick, -1..1
			bool snap_armed = true;
			uint32_t pictures = 0, pictures_were = 0, no_picture = 0;

			// As the last picture took them: Tommy's body is drawn to match.
			bool drawn = false;
			V3 eye;
			Basis look;
			bool hand_seen[2] = {};
			V3 hand_at[2];
			Basis hand_turn[2];

			// The game's own routines, called from here one after another.
			Call calls[6];
			int call_count = 0, call_at = 0;
			bool calling = false;
			uint32_t kept_a0 = 0, kept_ra = 0, kept_sp = 0, kept_ignore = 0;

			// Shooting.
			uint32_t gun_type = 0;
			V3 shot_from, shot_to, shot_speed;
			Basis shot_turn;
			uint32_t shot_at = 0; // who
			bool armed = false; // something to throw is held ready
			Trail trail[2];
			float swing_wait[2] = {};
			bool swinging[2] = {};
			V3 swing_at[2];
			int want_slot = -1;
			bool put_away = false;
			bool grip_was[2] = {};
			int near_pocket = 0;
			int slot_was = 0, arsenal_wait = 0;

			// The rifle's scope.
			bool scope = false;
			float zoom = 5;
			Basis scope_look;
			bool scope_fresh = true;
			int kept_mode = -1, shot_mode = -1;

			// In a car.
			bool wheel[2] = {}; // which hands hold it
			float wheel_from[2] = {}, wheel_turn = 0, wheel_kept = 0;
			bool car_gun = false;
			bool radio_touched = false;

			// A cutscene: Tommy's figure in it, and the eyes' place on it.
			uint32_t actor = 0;
			bool actor_near = false, actor_fresh = true, actor_head = false;
			V3 actor_eye, actor_off;
			float actor_faces = 0;
			int actor_turn = 0;

			float duck = 0; // how far below his standing height Tommy's head is
			float narrow = 0;
			bool turn_to = false;
			uint32_t steps = 0;
			uint32_t gp = 0; // where the game's small data are
			bool trigger_held = false;
			uint32_t next_shot = 0; // the game's clock, ms
			float kick = 0;         // the gun's jump, 1 fading to 0
			uint32_t random = 1;
			// The seat is sprung: the head turns with the car, but its shaking over the road reaches it softened.
			struct Ride
			{
				bool on = false;
				uint32_t car = 0;
				float nose = 0, side = 0, z = 0, climb = 0;
				float lift = 0;
				Basis turn;
			};
			Ride ride;
			struct Picture
			{
				uint32_t serial;
				float tan_h;
				uint32_t buffer;
			};
			Picture waiting[3] = {}; // drawn, not yet on the display
			uint32_t waiting_count = 0;
		};
		State g;

		struct Settings
		{
			bool smooth_turn = true;
			float turn_speed = 130; // degrees a second
			float snap = 30;
			float eye_height = 0.68f;
			float lens = 0; // tangent of half the width; 0: the headset's
			bool trails = false;
			bool body = true;
			bool arms = true;
			float aim_help = 14; // degrees off the line at which a person is still hit; 0: none
			float grip_back = 0.09f, grip_down = 0.03f; // from where the controller points to the wrist
			bool scope = true;     // the rifle at the eye
			bool two_hands = true; // the left grip steadies a long gun
			bool guns = false, throwing = true, melee = true, pockets = true, drive_by = true, wheel = true, lean = true, radio = true;
			bool dot = true;       // on who'd be hit
			bool turn_body = true;
			bool glare = false;
			bool watch = false;    // the game's display only while the left wrist is looked at
			bool scenes = true;    // cutscenes from Tommy's head
			bool comfort = false;  // a narrower view while the stick turns
		};
		Settings s_set;

		// What the libretro thread needs.
		std::atomic<int> s_scene{0};
		std::atomic<float> s_pad_turn{0};
		float s_gas = 0, s_brake = 0; // PadNow's alone
		std::chrono::steady_clock::time_point s_pedal_time;
		std::atomic<bool> s_gun_in_hand{false}, s_photo{false}, s_wheel_held{false}, s_car_gun{false};
		std::atomic<float> s_steer{0}, s_lean{0}, s_car_speed{0}; // metres a second
		std::atomic<bool> s_scoped{false};
		std::atomic<int> s_radio{0}; // vsyncs the button is still down

		// ---- development: a script of the hands and head (PSXR_DEV_HANDS=file) ----

		struct DevLine
		{
			uint32_t frame;
			std::string key;
			float v[6];
		};
		std::vector<DevLine> s_dev;
		bool s_dev_on = false, s_dev_head = false;
		uint32_t s_dev_frame = 0;
		std::mutex s_dev_mutex;
		Input s_dev_input;
		V3 s_dev_fly;
		float s_dev_fly_speed = 0;
		float s_dev_tan = 0;
		bool s_dev_trace = false; // the car's place and lie, each step
		float s_dev_give[3] = {}; // a weapon: its type, its model, how many shots
		float s_dev_bike = 0; // make a motorbike of this model and stand beside it
		float s_dev_meet = 0; // put Tommy so far from the nearest person, facing them
		float s_dev_place[3][5] = {}; // head, left, right: x, y, z metres; yaw, pitch degrees

		void TurnOf(float yaw, float pitch, float* q)
		{
			const float y = yaw * kPi / 360.0f, p = pitch * kPi / 360.0f;
			const float cy = std::cos(y), sy = std::sin(y), cp = std::cos(p), sp = std::sin(p);
			q[0] = cy * sp;
			q[1] = sy * cp;
			q[2] = -sy * sp;
			q[3] = cy * cp;
		}

		void DevLoad()
		{
			s_dev.clear();
			s_dev_on = s_dev_head = false;
			s_dev_frame = 0;
			const char* path = std::getenv("PSXR_DEV_HANDS");
			std::FILE* f = path && *path ? std::fopen(path, "r") : nullptr;
			if (!f)
				return;
			char line[256], key[32];
			while (std::fgets(line, sizeof(line), f))
			{
				DevLine d{};
				if (std::sscanf(line, "%u %31s %f %f %f %f %f %f", &d.frame, key, &d.v[0], &d.v[1], &d.v[2], &d.v[3], &d.v[4], &d.v[5]) >= 2 &&
					line[0] != '#')
				{
					d.key = key;
					s_dev.push_back(d);
				}
			}
			std::fclose(f);
			s_dev_on = true;
			std::lock_guard lock(s_dev_mutex);
			s_dev_input = {};
			s_dev_input.hands_valid = true;
			std::memset(s_dev_place, 0, sizeof(s_dev_place));
			const float left[5] = {-0.2f, -0.35f, -0.35f, 0, 0}, right[5] = {0.2f, -0.35f, -0.35f, 0, 0};
			std::memcpy(s_dev_place[1], left, sizeof(left));
			std::memcpy(s_dev_place[2], right, sizeof(right));
			Log("a script of %zu lines plays the hands", s_dev.size());
		}

		void DevStep(Input& in)
		{
			std::lock_guard lock(s_dev_mutex);
			s_dev_frame++;
			for (const DevLine& d : s_dev)
			{
				if (d.frame != s_dev_frame)
					continue;
				const std::string& k = d.key;
				Hand& l = s_dev_input.hand[0];
				Hand& r = s_dev_input.hand[1];
				if (k == "ls")
					l.stick[0] = d.v[0], l.stick[1] = d.v[1];
				else if (k == "rs")
					r.stick[0] = d.v[0], r.stick[1] = d.v[1];
				else if (k == "lt")
					l.trigger = d.v[0];
				else if (k == "rt")
					r.trigger = d.v[0];
				else if (k == "lg")
					l.grip = d.v[0];
				else if (k == "rg")
					r.grip = d.v[0];
				else if (k == "ls3")
					l.stick_click = d.v[0] > 0;
				else if (k == "rs3")
					r.stick_click = d.v[0] > 0;
				else if (k == "go")
					Put(Get<uint32_t>(kPlayer) + 0x30, V3{d.v[0], d.v[1], d.v[2]});
				else if (k == "fly") // from here to there, metres a second
				{
					s_dev_fly = {d.v[0], d.v[1], d.v[2]};
					s_dev_fly_speed = d.v[3];
				}
				else if (k == "meet")
					s_dev_meet = d.v[0];
				else if (k == "blips") // the places on the radar, and where he is
				{
					const V3 me = Get<V3>(Get<uint32_t>(kPlayer) + 0x30);
					Log("he is at %.1f %.1f %.1f", me.x, me.y, me.z);
					for (uint32_t a = 0x00500000; a < 0x00780000; a += 4)
					{
						const V3 p = Get<V3>(a);
						const float d = std::hypot(p.x - me.x, p.y - me.y);
						if (d > 1.5f && d < 40 && std::abs(p.z - me.z) < 3 && p.z == p.z && Get<float>(a - 4) != p.x)
							Log("at %x: %.2f %.2f %.2f, %.1f away; around it %x %x %x %x", a, p.x, p.y, p.z, d, Get<uint32_t>(a - 8), Get<uint32_t>(a - 4),
								Get<uint32_t>(a + 12), Get<uint32_t>(a + 16));
					}
				}
				else if (k == "give")
					std::memcpy(s_dev_give, d.v, sizeof(s_dev_give));
				else if (k == "trace")
					s_dev_trace = d.v[0] != 0;
				else if (k == "bike")
					s_dev_bike = d.v[0];
				else if (k == "tan") // the headset's view
					s_dev_tan = d.v[0];
				else if (k == "btn")
					s_dev_input.buttons = static_cast<uint32_t>(d.v[0]);
				else if (k == "head" || k == "lp" || k == "rp")
				{
					std::memcpy(s_dev_place[k == "head" ? 0 : k == "lp" ? 1 : 2], d.v, sizeof(float) * 5);
					s_dev_head |= k == "head";
				}
				else if (k == "poke") // address (hex digits as decimal are awkward: high and low halves), value
					Put<uint32_t>((static_cast<uint32_t>(d.v[0]) << 16) + static_cast<uint32_t>(d.v[1]),
						(static_cast<uint32_t>(d.v[2]) << 16) + static_cast<uint32_t>(d.v[3]));
				else if (k == "pokef")
					Put<float>((static_cast<uint32_t>(d.v[0]) << 16) + static_cast<uint32_t>(d.v[1]), d.v[2]);
			}
			if (s_dev_fly_speed > 0)
			{
				const uint32_t ped = Get<uint32_t>(kPlayer);
				const V3 at = Get<V3>(ped + 0x30), to = s_dev_fly - at;
				const float step = s_dev_fly_speed * kStep;
				if (Length(to) < step)
					s_dev_fly_speed = 0;
				else if (Pointer(ped))
				{
					Put(ped + 0x30, at + Unit(to) * step);
					Put(ped + 0x6C, V3{});
					g.heading = HeadingOf(to);
				}
			}
			const auto place = [](const float* p, float* pos, float* quat) {
				pos[0] = p[0];
				pos[1] = 1.6f + p[1];
				pos[2] = p[2];
				TurnOf(p[3], p[4], quat);
			};
			place(s_dev_place[0], s_dev_input.head_pos, s_dev_input.head_quat);
			for (int h = 0; h < 2; h++)
			{
				s_dev_input.hand[h].active = true;
				place(s_dev_place[h + 1], s_dev_input.hand[h].pos, s_dev_input.hand[h].quat);
			}
			Input out = s_dev_input;
			out.serial = in.serial;
			out.view_tan = s_dev_tan > 0 ? s_dev_tan : in.view_tan;
			out.head_valid = true;
			if (!s_dev_head)
			{
				// The bench's own head (pose=), as the app gives it.
				out.head_valid = in.head_valid;
				std::memcpy(out.head_pos, in.head_pos, sizeof(out.head_pos));
				std::memcpy(out.head_quat, in.head_quat, sizeof(out.head_quat));
			}
			in = out;
		}

		// ---- where the eyes are ----

		/// Tommy's figure in the cutscene that plays, 0 where he has none.
		uint32_t Actor()
		{
			const uint32_t count = g.gp ? Get<uint32_t>(g.gp - 0x7A0) : 0;
			if (count > 60)
				return 0;
			for (uint32_t i = 0; i < count; i++)
			{
				const uint32_t o = Get<uint32_t>(kCast + 4 * i);
				if (!Pointer(o) || !Pointer(Get<uint32_t>(o + kPedClump)))
					continue;
				const uint32_t info = Get<uint32_t>(kModels + 4 * Get<uint16_t>(o + 0x54));
				if (Pointer(info) && Get<uint32_t>(info + 4) == 0x6C707363 && Get<uint16_t>(info + 8) == 0x7961) // "csplay"
					return o;
			}
			return 0;
		}

		Scene SceneNow()
		{
			const uint32_t ped = Get<uint32_t>(kPlayer);
			if (!Pointer(ped) || !g.in.head_valid)
				return Scene::Flat;
			const uint32_t cam = Get<uint8_t>(kActiveCam);
			if (cam > 2)
				return Scene::Flat;
			switch (Get<int16_t>(kCamMode + kCamSize * cam))
			{
				case 17: // a cutscene
				{
					// From his own head while the picture is of the place he is in; the rest stays on the screen.
					const uint32_t actor = s_set.scenes ? Actor() : 0;
					if (!actor)
						return Scene::Flat;
					const V3 at = Get<V3>(actor + 0x30);
					const float far = Length(Get<V3>(kCamera + kCamSize * cam + 0x304) - at);
					return Finite(at) && far < (g.scene == Scene::Cut ? 13.0f : 9.0f) ? Scene::Cut : Scene::Flat;
				}
				case 0:
				case 15: // a scripted shot
					return Scene::Flat;
				default:
					break;
			}
			return (Get<uint8_t>(ped + kPedInCar) != 0 && Pointer(Get<uint32_t>(ped + kPedCar))) ? Scene::Car : Scene::Foot;
		}

		/// The room as it stands in the world: its front, and the point where the head was put.
		struct Room
		{
			Basis turn;
			V3 eye;
			V3 Place(const float* pos) const { return eye + turn * FromXr(pos); }
			V3 PlaceFrom(const float* pos, V3 from) const
			{
				const float d[3] = {pos[0] - from.x, pos[1] - from.y, pos[2] - from.z};
				return eye + turn * FromXr(d);
			}
		};

		void Calibrate()
		{
			const Basis head = FromXrTurn(g.in.head_quat);
			g.head_from = {g.in.head_pos[0], g.in.head_pos[1], g.in.head_pos[2]};
			g.head_yaw_from = HeadingOf(head.f);
			g.calibrated = true;
		}

		/// Once a picture, before it is drawn.
		void Cushion()
		{
			State::Ride& a = g.ride;
			if (g.scene != Scene::Car || !Pointer(g.car))
			{
				a.on = false;
				return;
			}
			const Basis c = GetBasis(g.car);
			const float z = Get<V3>(g.car + 0x30).z;
			if (c.u.z < 0.7f || !std::isfinite(z)) // on its side or worse: as it is
			{
				a.on = false;
				return;
			}
			if (!a.on || a.car != g.car || std::abs(z - a.z) > 1.0f)
				a = {true, g.car, c.f.z, c.r.z, z, 0, 0, c};
			const float k = 1.0f - std::exp(-kStep / 0.25f), most = 0.09f;
			a.nose = std::clamp(a.nose + (c.f.z - a.nose) * k, c.f.z - most, c.f.z + most);
			a.side = std::clamp(a.side + (c.r.z - a.side) * k, c.r.z - most, c.r.z + most);
			// Its height goes on as it climbs or falls: a hill isn't lagged behind, a bump is.
			const float guess = a.z + a.climb, miss = z - guess;
			a.z = std::clamp(guess + miss * 0.16f, z - 0.07f, z + 0.07f);
			a.climb = std::clamp(a.climb + miss * 0.016f, -1.0f, 1.0f);
			a.lift = a.z - z;
			const V3 f = Unit(Unit(V3{c.f.x, c.f.y, 0}) * std::sqrt(1.0f - a.nose * a.nose) + V3{0, 0, a.nose});
			const V3 r0{c.r.x, c.r.y, a.side}, r = Unit(r0 - f * Dot(r0, f));
			a.turn = {r, f, Cross(r, f)};
			if (!Finite(r) || !Finite(f))
				a.on = false;
			if (s_dev_trace)
				Log("RIDE %u %.4f %.4f %.4f %.4f %.4f %.4f", g.pictures, z, z + a.lift, c.f.z, a.nose, c.r.z, a.side);
		}

		Room RoomNow(uint32_t ped)
		{
			Room room;
			if (g.scene == Scene::Car)
			{
				const Basis car = g.ride.on ? g.ride.turn : GetBasis(g.car);
				const V3 seat = g.seat_known ? g.seat : car.In(Get<V3>(ped + 0x30) - Get<V3>(g.car + 0x30));
				room.turn = car * Heading(-g.head_yaw_from);
				room.eye = Get<V3>(g.car + 0x30) + V3{0, 0, g.ride.on ? g.ride.lift : 0.0f} + car * (seat + V3{0, 0.12f, 0.62f});
			}
			else if (g.scene == Scene::Cut)
			{
				room.turn = Heading(g.heading - g.head_yaw_from);
				room.eye = g.actor_eye;
			}
			else
			{
				room.turn = Heading(g.heading - g.head_yaw_from);
				room.eye = Get<V3>(ped + 0x30) + V3{0, 0, s_set.eye_height - g.duck};
			}
			return room;
		}

		/// A hand in the world: where its wrist is; forward along the pointing line, right, up.
		void HandNow(const Room& room, int h, V3& at, Basis& turn)
		{
			const Hand& hand = g.in.hand[h];
			turn = room.turn * FromXrTurn(hand.quat);
			at = room.PlaceFrom(hand.pos, g.head_from) - turn.f * s_set.grip_back - turn.u * s_set.grip_down;
			// A long gun lies along both hands while the left one grips it.
			const Hand& left = g.in.hand[0];
			if (h == 1 && s_set.two_hands && g.scene == Scene::Foot && LongGun(g.gun_type) && left.active && left.grip > 0.5f)
			{
				const V3 to = room.PlaceFrom(left.pos, g.head_from) - at;
				const float far = Length(to);
				if (const V3 f = Unit(to); far > 0.12f && far < 0.9f && Dot(f, turn.f) > 0.5f)
				{
					const V3 r = Unit(Cross(f, turn.u));
					turn = {r, f, Cross(r, f)};
				}
			}
		}
		bool HandSeen(int h) { return g.in.hands_valid && g.in.hand[h].active; }

		// ---- Tommy's body ----

		uint32_t Skeleton(uint32_t ped)
		{
			// The clump's frame, its first child, and the skeleton hung on one of them.
			const uint32_t frame = Get<uint32_t>(Get<uint32_t>(ped + kPedClump) + 4);
			for (uint32_t f = Get<uint32_t>(frame + 0x98); Pointer(f); f = Get<uint32_t>(f + 0x9C))
			{
				for (uint32_t o = 0xA0; o < 0xC0; o += 4)
				{
					const uint32_t s = Get<uint32_t>(f + o);
					if (Pointer(s) && Get<uint32_t>(s + 4) == 24 && Pointer(Get<uint32_t>(s + 0x28)) && Pointer(Get<uint32_t>(s + 0x30)))
						return s;
				}
			}
			return 0;
		}

		struct Bones
		{
			uint32_t at[64] = {};
			bool Read(uint32_t ped)
			{
				const uint32_t s = Skeleton(ped);
				if (!s)
					return false;
				const uint32_t m = Get<uint32_t>(s + 0x28), ids = Get<uint32_t>(s + 0x30);
				for (uint32_t i = 0; i < 24; i++)
				{
					if (const uint32_t id = Get<uint32_t>(ids + 16 * i); id < 64)
						at[id] = m + 0x40 * i;
				}
				for (const int b : {kSpine, kNeck, kHead, kRightCollar, kRightArm, kRightFore, kRightHand, kRightFingers, kLeftCollar, kLeftArm,
						 kLeftFore, kLeftHand, kLeftFingers})
				{
					if (!at[b])
						return false;
				}
				return true;
			}
			V3 Pos(int b) const { return Get<V3>(at[b] + 0x30); }
			void SetPos(int b, V3 p) const { Put(at[b] + 0x30, p); }
			Basis Turn(int b) const { return GetBasis(at[b]); }
			void SetTurn(int b, const Basis& t) const { PutBasis(at[b], t); }
			void Shrink(int b) const { PutBasis(at[b], Basis{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}); }
		};

		/// The arm from its shoulder to a wrist put at `wrist`, the hand turned so its fingers lie along `turn.f`.
		void PutArm(const Bones& b, bool right, V3 wrist, const Basis& turn, const Basis& body)
		{
			const int arm = right ? kRightArm : kLeftArm, fore = arm + 1, hand = arm + 2, fingers = arm + 3, collar = arm - 1;
			V3 shoulder = b.Pos(arm);
			const float upper = std::clamp(Length(b.Pos(fore) - shoulder), 0.1f, 0.6f);
			const float lower = std::clamp(Length(b.Pos(hand) - b.Pos(fore)), 0.1f, 0.6f);
			V3 reach = wrist - shoulder;
			float far = Length(reach);
			if (const float most = (upper + lower) * 0.995f; far > most)
			{
				// The shoulder gives, so the hand is where the player's is.
				const V3 give = reach * ((far - most) / far);
				shoulder = shoulder + give;
				b.SetPos(collar, b.Pos(collar) + give * 0.6f);
				reach = wrist - shoulder;
				far = most;
			}
			far = std::max(far, std::abs(upper - lower) + 0.03f);
			const V3 along = Unit(reach);
			const float cosine = std::clamp((upper * upper + far * far - lower * lower) / (2 * upper * far), -1.0f, 1.0f);
			const float side = std::sqrt(1 - cosine * cosine);
			const V3 out = body.r * (right ? 0.45f : -0.45f) - body.u * 0.85f - body.f * 0.25f;
			const V3 bend = Unit(out - along * Dot(out, along));
			const V3 elbow = shoulder + along * (upper * cosine) + bend * (upper * side);

			const Basis hand_was = b.Turn(hand);
			const V3 finger_off = hand_was.In(b.Pos(fingers) - b.Pos(hand));
			const Basis finger_was = b.Turn(fingers);
			const Basis finger_in = {hand_was.In(finger_was.r), hand_was.In(finger_was.f), hand_was.In(finger_was.u)};

			const V3 x1 = Unit(elbow - shoulder), x2 = Unit(wrist - elbow);
			V3 hinge = Cross(x2, x1);
			hinge = Length(hinge) > 0.02f ? Unit(hinge) : Unit(Cross(bend, along));
			b.SetPos(arm, shoulder);
			b.SetTurn(arm, {x1, Cross(hinge, x1), hinge});
			b.SetPos(fore, elbow);
			b.SetTurn(fore, {x2, Cross(hinge, x2), hinge});
			// The hand: fingers forward, the palm inward; the game hangs the gun on exactly this.
			const Basis h = right ? Basis{turn.f, turn.r * -1.0f, turn.u} : Basis{turn.f, turn.r, turn.u * -1.0f};
			b.SetPos(hand, wrist);
			b.SetTurn(hand, h);
			b.SetPos(fingers, wrist + h * finger_off);
			b.SetTurn(fingers, h * finger_in);
		}

		/// Tommy is about to be drawn, his bones ready: the body under the player's eyes, no head, the arms to the hands.
		void DressTommy(uint32_t ped)
		{
			Bones b;
			if (!g.drawn || g.scene == Scene::Flat || g.scene == Scene::Cut || !b.Read(ped))
				return;
			{
				// His head as the game has it: down when he crouches or falls.
				const float up = b.Pos(kHead).z - Get<float>(ped + 0x38);
				const float drop = g.scene == Scene::Foot ? std::clamp(0.45f - up, 0.0f, 0.9f) : 0.0f;
				g.duck += (drop - g.duck) * 0.2f;
			}
			if (!s_set.body || g.scope)
			{
				for (const uint32_t m : b.at)
				{
					if (m)
						PutBasis(m, Basis{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}});
				}
				return;
			}
			const Basis body = g.scene == Scene::Car ? GetBasis(g.car) : Heading(HeadingOf(Get<V3>(ped + 0x10)));
			// The neck stays behind and below the eyes, however the walk leans.
			const V3 neck = g.eye - body.f * 0.13f - Heading(HeadingOf(g.look.f)).f * 0.05f;
			V3 move = neck - b.Pos(kNeck);
			move.z = std::min(0.0f, g.eye.z - 0.17f - b.Pos(kNeck).z);
			for (const uint32_t m : b.at)
			{
				if (m)
					Put(m + 0x30, Get<V3>(m + 0x30) + move);
			}
			const V3 stump = b.Pos(kNeck) - Unit(b.Pos(kNeck) - b.Pos(kSpine)) * 0.03f;
			for (const int h : {kNeck, kHead})
			{
				b.Shrink(h);
				b.SetPos(h, stump);
			}
			if (!s_set.arms)
				return;
			for (int h = 0; h < 2; h++)
			{
				if (!g.hand_seen[h])
					continue;
				Basis turn = g.hand_turn[h];
				V3 at = g.hand_at[h];
				if (h == 1 && g.kick > 0.01f)
				{
					// The gun jumps up and back.
					const float a = g.kick * 0.16f, c = std::cos(a), s = std::sin(a);
					turn = {turn.r, turn.f * c + turn.u * s, turn.u * c - turn.f * s};
					at = at - turn.f * (0.03f * g.kick);
				}
				PutArm(b, h == 1, at, turn, body);
			}
		}

		// ---- in a cutscene ----

		/// Where he is in the scene now: his body's place, and the head above it as it is held on the whole. The nods and the
		/// steps of the acting don't shake the eyes; a new shot puts them there at once.
		void FollowActor()
		{
			const uint32_t actor = Actor();
			if (!actor)
				return;
			const V3 at = Get<V3>(actor + 0x30);
			const float faces = g.actor_head ? g.actor_faces : HeadingOf(GetBasis(actor).f);
			const V3 to = at + (g.actor_head ? g.actor_off : V3{0, 0, 0.66f});
			if (!Finite(to))
				return;
			// Which way he faces is known once he has been drawn.
			if (g.actor_fresh || actor != g.actor || Length(to - g.actor_eye) > 1.2f)
			{
				g.actor = actor;
				g.actor_fresh = !g.actor_head;
				g.actor_eye = to;
				g.heading = faces;
				g.actor_turn = 0;
				Calibrate();
				return;
			}
			g.actor_eye = g.actor_eye + (to - g.actor_eye) * 0.12f;
			// He has turned well away, and stays so: the room turns after him, at once.
			g.actor_turn = std::abs(Wrap(faces - g.heading)) > 1.2f ? g.actor_turn + 1 : 0;
			if (g.actor_turn > 45)
			{
				g.actor_turn = 0;
				g.heading = faces;
			}
		}

		/// His figure is about to be drawn: where the head is, and then no head before the eyes.
		void DressActor(uint32_t o)
		{
			if (g.scene != Scene::Cut || o != Actor())
				return;
			// The clump's skeleton, faces and fingers and all.
			const uint32_t frame = Get<uint32_t>(Get<uint32_t>(o + kPedClump) + 4);
			for (uint32_t f = Get<uint32_t>(frame + 0x98); Pointer(f); f = Get<uint32_t>(f + 0x9C))
			{
				for (uint32_t p = 0xA0; p < 0xC0; p += 4)
				{
					const uint32_t s = Get<uint32_t>(f + p);
					const uint32_t count = Pointer(s) ? Get<uint32_t>(s + 4) : 0;
					const uint32_t m = count ? Get<uint32_t>(s + 0x28) : 0, ids = count ? Get<uint32_t>(s + 0x30) : 0;
					if (count < 20 || count > 80 || !Pointer(m) || !Pointer(ids))
						continue;
					V3 head, neck, spine;
					Basis chest;
					for (uint32_t i = 0; i < count; i++)
					{
						const uint32_t id = Get<uint32_t>(ids + 16 * i);
						if (id == kHead || id == kNeck || id == kSpine)
							(id == kHead ? head : id == kNeck ? neck : spine) = Get<V3>(m + 0x40 * i + 0x30);
						if (id == kSpine)
							chest = GetBasis(m + 0x40 * i); // r up along it, f out of it
					}
					const V3 at = Get<V3>(o + 0x30);
					// Lying back, it is his feet that are ahead.
					V3 ahead = chest.f - chest.r * std::clamp(chest.f.z, 0.0f, 1.0f);
					ahead.z = 0;
					if (!Finite(ahead) || Length(ahead) < 0.1f)
						return;
					const V3 off = head - at + Unit(ahead) * 0.08f + V3{0, 0, 0.09f};
					if (s_dev_on && g.pictures % 60 == 0)
						Log("actor at %.1f %.1f %.1f, head %.2f %.2f %.2f from it", at.x, at.y, at.z, off.x, off.y, off.z);
					if (!Finite(off) || Length(off) > 2.0f)
						return;
					g.actor_off = g.actor_head ? g.actor_off + (off - g.actor_off) * 0.06f : off;
					g.actor_head = true;
					g.actor_faces = HeadingOf(ahead);
					const V3 stump = neck - Unit(neck - spine) * 0.03f;
					for (uint32_t i = 0; i < count; i++)
					{
						const uint32_t id = Get<uint32_t>(ids + 16 * i);
						if (id != kHead && id != kNeck && id < 5000)
							continue;
						PutBasis(m + 0x40 * i, Basis{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}});
						Put(m + 0x40 * i + 0x30, stump);
					}
					return;
				}
			}
		}

		// ---- shooting ----

		uint32_t GunType(uint32_t gun) { return Get<uint32_t>(gun); }
		uint32_t GunNow(uint32_t ped)
		{
			const int slot = Get<int8_t>(ped + kPedGunSlot);
			return slot >= 0 && slot < 10 ? ped + kPedGuns + kGunSize * static_cast<uint32_t>(slot) : 0;
		}

		/// Who the line comes nearest to, and where on them: in front, in range, no more than `help` degrees off.
		uint32_t FindTarget(uint32_t me, uint32_t gp, V3 from, V3 dir, float range, float help, V3& point)
		{
			const uint32_t pool = Get<uint32_t>(gp + static_cast<uint32_t>(kGpPeds));
			if (!Pointer(pool) || help <= 0)
				return 0;
			const uint32_t first = Get<uint32_t>(pool), flags = Get<uint32_t>(pool + 4), count = Get<uint32_t>(pool + 8);
			if (!Pointer(first) || flags < 0x100000 || count > 400)
				return 0;
			uint32_t best = 0;
			float best_off = help * kPi / 180.0f;
			for (uint32_t i = 0; i < count; i++)
			{
				const uint32_t ped = first + 0x700 * i;
				if ((Get<uint8_t>(flags + i) & 0x80) || ped == me)
					continue;
				const uint32_t state = Get<uint32_t>(ped + kPedState);
				if (state == 0x36 || state == 0x37 || Get<float>(ped + kPedHealth) <= 0)
					continue;
				if (g.scene == Scene::Car && Get<uint8_t>(ped + kPedInCar) && Get<uint32_t>(ped + kPedCar) == g.car)
					continue; // with him in the car
				const V3 at = Get<V3>(ped + 0x30);
				const float along = Dot(at - from, dir);
				if (along < 0.3f || along > range)
					continue;
				// The point of them, from the shins to the top of the head, nearest the line.
				const V3 on = from + dir * along;
				const V3 p = {at.x, at.y, std::clamp(on.z, at.z - 0.7f, at.z + 0.72f)};
				const V3 to = p - from;
				const float off = std::acos(std::clamp(Dot(Unit(to), dir), -1.0f, 1.0f));
				if (off < best_off)
				{
					best_off = off;
					best = ped;
					point = p;
				}
			}
			return best;
		}

		uint32_t ShotPause(uint32_t type, uint32_t info)
		{
			switch (type)
			{
				case kPython:
					return 380;
				case kShotgun:
					return 850;
				case kSpas:
					return 320;
				case kStubby:
					return 550;
				case kSniper:
					return 1300;
				case kLaserSniper:
					return 450;
				case kRocket:
					return 1200;
				case kDetonator:
					return 500;
				default:
					return std::clamp<uint32_t>(Get<uint32_t>(info + 8), 30, 1000);
			}
		}

		uint32_t SlotGun(uint32_t ped, int slot) { return ped + kPedGuns + kGunSize * static_cast<uint32_t>(slot); }
		/// Something is in that pocket: a gun with bullets, or what one hits with.
		bool SlotFull(uint32_t ped, int slot)
		{
			const uint32_t gun = SlotGun(ped, slot), type = GunType(gun);
			return type != 0 && type <= kPhotoCamera && (type <= kChainsaw || Get<int32_t>(gun + 0xC) > 0 || Get<int32_t>(gun + 8) > 0);
		}

		Call* Queue(uint32_t fn, int kind)
		{
			if (g.call_count >= static_cast<int>(std::size(g.calls)))
				return nullptr;
			Call& c = g.calls[g.call_count++];
			c = {};
			c.fn = fn;
			c.kind = kind;
			return &c;
		}

		// Where a call's own places in memory are, from the stack pointer it is given: after its arguments.
		constexpr uint32_t kCallStack = 0x180, kCallPlace = 0x80;

		void QueueTakeSlot(uint32_t ped, int slot)
		{
			if (Call* c = Queue(kTakeSlot, kCallOther))
				c->a[0] = ped, c->a[1] = static_cast<uint32_t>(slot);
		}
		void QueueGun(uint32_t ped, uint32_t gun, int kind)
		{
			if (Call* c = Queue(kFireGun, kind))
				c->a[0] = gun, c->a[1] = ped;
		}

		/// The living body nearest a point, within so many metres on the ground.
		uint32_t NearestBody(uint32_t me, uint32_t gp, V3 p, float most)
		{
			const uint32_t pool = Get<uint32_t>(gp + static_cast<uint32_t>(kGpPeds));
			if (!Pointer(pool))
				return 0;
			const uint32_t first = Get<uint32_t>(pool), flags = Get<uint32_t>(pool + 4), count = Get<uint32_t>(pool + 8);
			if (!Pointer(first) || flags < 0x100000 || count > 400)
				return 0;
			uint32_t best = 0;
			for (uint32_t i = 0; i < count; i++)
			{
				const uint32_t ped = first + 0x700 * i;
				if ((Get<uint8_t>(flags + i) & 0x80) || ped == me || Get<float>(ped + kPedHealth) <= 0)
					continue;
				const V3 d = Get<V3>(ped + 0x30) - p;
				if (const float far = std::hypot(d.x, d.y); far < most && std::abs(d.z) < 1.2f)
				{
					most = far;
					best = ped;
				}
			}
			return best;
		}

		/// The trigger, for this turn of Tommy's.
		void PlanShot(uint32_t ped, uint32_t gp, uint32_t gun, uint32_t type, const Room& room)
		{
			const bool pulled = g.in.hand[1].trigger > (g.trigger_held ? 0.35f : 0.5f);
			const bool again = g.trigger_held;
			const uint32_t now = Get<uint32_t>(gp + static_cast<uint32_t>(kGpTime));
			if (!Ours(type) || (Thrown(type) && !s_set.throwing))
			{
				g.trigger_held = pulled;
				g.armed = false;
				return;
			}
			V3 wrist;
			Basis turn;
			HandNow(room, 1, wrist, turn);
			if (!Finite(wrist) || !Finite(turn.f))
				return;
			if (Thrown(type))
			{
				g.trigger_held = pulled;
				if (pulled && !again && static_cast<int32_t>(now - g.next_shot) >= 0)
				{
					g.armed = true;
					s_host->buzz(1, 0.4f, 0.04f);
				}
				if (pulled || !g.armed)
					return;
				// Let go: it flies as the hand moved, a little further than the arm alone would send it.
				g.armed = false;
				V3 best;
				for (uint32_t ago = 0; ago < 6; ago++)
				{
					if (const V3 v = g.trail[1].Speed(3, ago); Length(v) > Length(best))
						best = v;
				}
				const V3 v = room.turn * best;
				const float speed = Length(v);
				V3 fly = speed > 1.0f ? v * (std::min(speed * 2.0f, 24.0f) / speed) : turn.f * 3.0f + V3{0, 0, 1};
				g.shot_speed = fly * (1.0f / 50.0f); // the game's metres a fiftieth of a second
				g.shot_from = wrist + turn.f * 0.1f;
				g.next_shot = now + 600;
				QueueGun(ped, gun, kCallGun);
				return;
			}
			if (!pulled)
			{
				g.trigger_held = false;
				return;
			}
			const bool stream = Automatic(type) || type == kFlamer;
			if ((again && !stream) || static_cast<int32_t>(now - g.next_shot) < 0 || Get<uint32_t>(gun + 4) > 1)
			{
				// Too soon, or the gun is being loaded: a pull then still counts once it can fire.
				g.trigger_held = again;
				return;
			}
			g.trigger_held = true;
			const uint32_t info = kGunInfo + kGunInfoSize * type;
			V3 muzzle = Get<V3>(info + 0x28);
			if (Rifle(type))
				muzzle = {0.6f, 0, 0.1f};
			V3 from = wrist + turn.f * std::min(muzzle.x, 0.9f) - turn.r * muzzle.y + turn.u * muzzle.z;
			V3 dir = turn.f;
			float help = s_set.aim_help;
			if (g.scope)
			{
				from = g.eye;
				dir = g.scope_look.f;
				help = std::min(help, 1.0f);
			}
			else if (type == kRocket || type == kFlamer)
				help *= 0.5f;
			const float range = std::max(Get<float>(info + 4), 30.0f);
			V3 at = from + dir * range;
			g.shot_at = FindTarget(ped, gp, from, dir, range, help, at);
			// A bullet goes on through the point.
			dir = Unit(at - from);
			g.shot_from = from;
			g.shot_to = from + dir * range;
			const V3 r = Unit(Cross(dir, {0, 0, 1}));
			g.shot_turn = {r, dir, Cross(r, dir)};
			g.next_shot = now + ShotPause(type, info);
			QueueGun(ped, gun, kCallGun);
		}

		/// A swung fist or bat: whom it meets is hit, by the game's own rules for the weapon.
		void PlanHits(uint32_t ped, uint32_t gp, uint32_t gun, uint32_t type, const Room& room)
		{
			if (type == kChainsaw)
			{
				const uint32_t now = Get<uint32_t>(gp + static_cast<uint32_t>(kGpTime));
				if (g.in.hand[1].trigger > 0.4f && static_cast<int32_t>(now - g.next_shot) >= 0)
				{
					V3 wrist;
					Basis turn;
					HandNow(room, 1, wrist, turn);
					g.shot_from = wrist + turn.f * 0.8f;
					g.next_shot = now + 100;
					QueueGun(ped, gun, kCallHit);
				}
				return;
			}
			for (int h = 1; h >= (type == 0 ? 0 : 1); h--)
			{
				const float speed = Length(g.trail[h].Speed(3));
				const float enough = type == 0 ? 1.9f : 3.0f;
				if (g.swing_wait[h] > 0 || !HandSeen(h))
					continue;
				const V3 end = room.PlaceFrom(g.in.hand[h].pos, g.head_from) + room.turn * (g.trail[h].Back(0) - FromXr(g.in.hand[h].pos));
				if (speed > enough)
				{
					g.swinging[h] = true;
					g.swing_at[h] = end;
				}
				else if (!g.swinging[h])
					continue;
				const uint32_t met = NearestBody(ped, gp, end, 0.6f);
				if (!met && speed > enough * 0.6f)
					continue; // still on its way
				g.swinging[h] = false;
				g.swing_wait[h] = 0.35f;
				g.shot_from = met ? end : g.swing_at[h];
				g.shot_at = met;
				QueueGun(ped, gun, kCallHit);
				if (met)
					s_host->buzz(h, 0.9f, 0.08f);
				return;
			}
		}

		void Plan(uint32_t ped, uint32_t gp)
		{
			const uint32_t gun = GunNow(ped), type = gun ? GunType(gun) : 0;
			if (g.put_away)
			{
				// Only out of sight: it stays the gun he has, and is back in the hand outside.
				g.put_away = false;
				if (Call* c = Queue(kDropModel, kCallOther))
					c->a[0] = ped, c->a[1] = 0xFFFFFFFFu;
				return;
			}
			if (g.want_slot >= 0)
			{
				const int slot = g.want_slot;
				g.want_slot = -1;
				QueueTakeSlot(ped, slot);
				return;
			}
			if (!HandSeen(1))
				return;
			const Room room = RoomNow(ped);
			if (g.scene == Scene::Car)
			{
				if (g.car_gun && HandGun(type))
					PlanShot(ped, gp, gun, type, room);
				return;
			}
			PlanShot(ped, gp, gun, type, room);
			if (s_set.melee && type <= kChainsaw && !g.call_count)
				PlanHits(ped, gp, gun, type, room);
			if (s_set.dot && !g.scope && (HandGun(type) || Rifle(type)))
			{
				V3 wrist, at;
				Basis turn;
				HandNow(room, 1, wrist, turn);
				const float range = std::max(Get<float>(kGunInfo + kGunInfoSize * type + 4), 30.0f);
				if (const uint32_t who = FindTarget(ped, gp, wrist, turn.f, range, s_set.aim_help, at); who)
				{
					if (Call* c = Queue(kGlowDot, kCallOther))
					{
						// A small red light on the chest, a little our side of it.
						const V3 chest = Get<V3>(who + 0x30) + V3{0, 0, 0.3f};
						Put(g.kept_sp - kCallStack + kCallPlace + 0x20, chest - Unit(chest - wrist) * 0.35f);
						const uint32_t a[8] = {ped + 0x51, 255, 24, 16, 255, g.kept_sp - kCallStack + kCallPlace + 0x20, 0, 0};
						std::copy(std::begin(a), std::end(a), c->a);
						c->f[0] = 0.07f;
						c->f[1] = 150.0f;
						c->f[3] = 1.5f;
					}
				}
			}
		}

		void CallDone(Regs& r)
		{
			const Call& c = g.calls[g.call_at - 1];
			if (g.shot_mode >= 0)
				Put<int16_t>(kCamMode + kCamSize * Get<uint8_t>(kActiveCam), static_cast<int16_t>(g.shot_mode));
			g.shot_mode = -1;
			Put(r.get(28) + static_cast<uint32_t>(kGpIgnore), g.kept_ignore);
			if (c.kind == kCallOther)
				return;
			const uint32_t type = GunType(c.a[0]);
			const bool fired = (r.get(2) & 0xFF) != 0;
			if (c.kind == kCallGun && fired)
			{
				g.kick = Automatic(type) ? 0.6f : type == kFlamer || Thrown(type) || type == kDetonator ? 0.0f : 1.0f;
				s_host->buzz(1, type == kRocket || (type >= kShotgun && type <= kStubby) ? 1.0f : type == kPython || Rifle(type) ? 0.9f : 0.6f,
					type == kRocket ? 0.15f : 0.06f);
			}
			if (s_dev_on)
				Log("%s with %u: %s, ammo %d, at %x (health %.0f)", c.kind == kCallGun ? "shot" : "hit", type, fired ? "fired" : "no",
					Get<int32_t>(c.a[0] + 0xC), g.shot_at, g.shot_at ? Get<float>(g.shot_at + kPedHealth) : 0.0f);
		}

		/// Tommy's turn to think, the start of his own routine: what the hands did is done here, by calling the game's own
		/// routines, which return to this same place.
		void Arsenal(uint32_t ped);
		void PlayerThinks(Regs& r)
		{
			const uint32_t ped = Get<uint32_t>(kPlayer), gp = r.get(28);
			if (g.calling)
				CallDone(r);
			else
			{
				if (r.get(4) != ped || g.scene == Scene::Flat || g.scene == Scene::Cut || !g.calibrated)
					return;
				g.kept_a0 = r.get(4);
				g.kept_ra = r.get(31);
				g.kept_sp = r.get(29);
				g.call_count = g.call_at = 0;
				if (s_dev_meet > 0)
				{
					const V3 me = Get<V3>(ped + 0x30);
					if (const uint32_t who = NearestBody(ped, gp, me, 80.0f))
					{
						const V3 to = Get<V3>(who + 0x30);
						V3 d = to - me;
						d.z = 0;
						Put(ped + 0x30, to - Unit(d) * s_dev_meet);
						g.heading = HeadingOf(d);
						Log("met %x, %.1f m away before, health %.0f", who, Length(d), Get<float>(who + kPedHealth));
					}
					s_dev_meet = 0;
				}
				if (s_dev_give[0] > 0)
				{
					const uint32_t type = static_cast<uint32_t>(s_dev_give[0]), model = static_cast<uint32_t>(s_dev_give[1]);
					if (Call* c = Queue(0x002ED800, kCallOther))
						c->a[0] = model, c->a[1] = 1;
					Queue(0x002E91B0, kCallOther);
					if (Call* c = Queue(0x001B4B00, kCallOther))
						c->a[0] = ped, c->a[1] = type, c->a[2] = static_cast<uint32_t>(s_dev_give[2]);
					s_dev_give[0] = 0;
				}
				else if (s_dev_bike > 0)
				{
					if (Call* c = Queue(0x0027EF00, kCallOther))
						c->a[0] = static_cast<uint32_t>(s_dev_bike);
					s_dev_bike = -1;
				}
				else if (s_dev_bike < 0)
				{
					const uint32_t pool = Get<uint32_t>(gp - 0x1248), first = Get<uint32_t>(pool), flags = Get<uint32_t>(pool + 4);
					const V3 me = Get<V3>(ped + 0x30);
					float nearest = 60;
					for (uint32_t i = 0; i < std::min(Get<uint32_t>(pool + 8), 200u); i++)
					{
						const uint32_t car = first + 0x650 * i;
						if (!(Get<uint8_t>(flags + i) & 0x80) && Get<uint32_t>(car + 0x2D4) == 5)
						{
							const V3 at = Get<V3>(car + 0x30), left = Get<V3>(car);
							if (Length(at - me) > nearest)
								continue;
							nearest = Length(at - me);
							Put(ped + 0x30, at - left * 1.0f + V3{0, 0, 0.5f});
							g.heading = HeadingOf(left);
							Log("the bike is %x at %.0f %.0f %.0f", car, at.x, at.y, at.z);
						}
					}
					s_dev_bike = 0;
				}
				else if (HandSeen(1) || g.put_away || g.want_slot >= 0)
					Plan(ped, gp);
				if (!g.call_count)
					Arsenal(ped);
				if (!g.call_count)
					return;
				g.calling = true;
			}
			if (g.call_at >= g.call_count)
			{
				g.calling = false;
				r.set(4, g.kept_a0);
				r.set(29, g.kept_sp);
				r.set(31, g.kept_ra);
				return;
			}
			const Call& c = g.calls[g.call_at++];
			const uint32_t sp = g.kept_sp - kCallStack;
			g.kept_ignore = Get<uint32_t>(gp + static_cast<uint32_t>(kGpIgnore));
			for (uint32_t i = 0; i < kCallPlace; i += 4)
				Put<uint32_t>(sp + i, 0);
			for (int i = 0; i < 8; i++)
				r.set(4 + i, c.a[i]);
			for (int i = 0; i < 4; i++)
				r.setf(12 + i, c.f[i]);
			if (c.kind != kCallOther)
			{
				Put(sp + kCallPlace, g.shot_from);
				r.set(6, sp + kCallPlace);
				if (Rifle(GunType(c.a[0])))
				{
					// The rifle fires from the game's camera, where that one is a scope.
					const uint32_t cam = kCamera + kCamSize * Get<uint8_t>(kActiveCam);
					Put(cam + 0x2F8, Unit(g.shot_to - g.shot_from));
					Put(cam + 0x304, g.shot_from);
					const uint32_t mode = kCamMode + kCamSize * Get<uint8_t>(kActiveCam);
					g.shot_mode = Get<int16_t>(mode);
					Put<int16_t>(mode, 7);
				}
			}
			r.set(29, sp);
			r.set(31, r.pc);
			r.jump = c.fn;
		}
		bool GunRunning() { return g.calling && g.call_at > 0 && g.calls[g.call_at - 1].kind == kCallGun; }

		/// The game tests a line for a bullet: (from, to, ...). Ours goes where the hand points.
		void AimBullet(Regs& r)
		{
			if (!GunRunning())
				return;
			const uint32_t type = GunType(g.calls[g.call_at - 1].a[0]);
			V3 to = g.shot_to;
			if (type >= kShotgun && type <= kStubby)
			{
				const auto spread = [&] {
					g.random = g.random * 1664525u + 1013904223u;
					return (static_cast<float>(g.random >> 16) / 32768.0f - 1.0f) * 0.035f;
				};
				const float far = Length(to - g.shot_from);
				to = to + V3{spread(), spread(), spread()} * far;
			}
			Put(r.get(4), g.shot_from);
			Put(r.get(5), to);
			if (g.scene == Scene::Car)
				Put(r.get(28) + static_cast<uint32_t>(kGpIgnore), g.car); // not into his own car
		}

		/// Rockets, flames and thrown things: the places in the game's routines where they get their way.
		void AimOther(int id, Regs& r)
		{
			if (!GunRunning())
				return;
			const uint32_t sp = r.get(29);
			switch (id)
			{
				case kRocketMuzzle: // (whether the game's camera looks along the launcher): no, and the step forward it then adds
					r.set(2, 0);
					Put(r.get(17), g.shot_from - Get<V3>(r.get(18) + 0x10));
					break;
				case kRocketTurn:
					if (r.get(17) == 16)
					{
						PutBasis(sp + 0xA0, g.shot_turn);
						Put(sp + 0xD0, g.shot_from);
					}
					break;
				case kThrowSpeed:
					if (r.get(17) != 16)
					{
						r.setf(21, g.shot_speed.x);
						r.setf(22, g.shot_speed.y);
						r.setf(23, g.shot_speed.z);
					}
					break;
				case kFlame:
					Put(sp + 0x70, g.shot_turn.f * 0.5f);
					Put(sp + 0x80, Get<V3>(sp + 0x60) + g.shot_turn.f * 0.5f);
					break;
			}
		}

		// ---- pockets, wheel, scope ----

		/// A hand as the body has it: right, forward and up from the eyes, the way the head faces.
		V3 FromHead(int h)
		{
			const Hand& hand = g.in.hand[h];
			const float d[3] = {hand.pos[0] - g.in.head_pos[0], hand.pos[1] - g.in.head_pos[1], hand.pos[2] - g.in.head_pos[2]};
			return Heading(HeadingOf(FromXrTurn(g.in.head_quat).f)).In(FromXr(d));
		}

		enum Pocket
		{
			kNowhere,
			kRightHip,
			kLeftHip,
			kRightShoulder,
			kLeftShoulder,
			kBelt,
			kBack,
		};
		Pocket PocketAt(V3 p)
		{
			if (std::abs(p.x) < (p.z > -0.45f ? 0.2f : 0.11f) && p.y > 0.0f && p.y < 0.25f && p.z > -0.6f && p.z < -0.24f)
				return kBelt;
			if (p.z < -0.45f && p.z > -1.0f)
			{
				if (p.x > 0.02f && p.x < 0.5f && p.y > -0.12f && p.y < 0.2f)
					return kRightHip;
				if (p.x < -0.02f && p.x > -0.5f && p.y > -0.25f && p.y < 0.22f)
					return kLeftHip;
				if (p.x > -0.1f && p.x < 0.5f && p.y <= -0.12f && p.y > -0.6f)
					return kBack;
			}
			if (p.z > -0.3f && p.z < 0.3f && p.y < 0.03f && p.y > -0.5f)
				return p.x > 0 ? kRightShoulder : kLeftShoulder;
			return kNowhere;
		}
		/// The slots a pocket holds, in the order it gives them.
		int PocketSlot(uint32_t ped, Pocket pocket)
		{
			static constexpr int kHeld[][4] = {{-1, -1, -1, -1}, {3, -1, -1, -1}, {5, -1, -1, -1}, {6, 4, 7, -1}, {8, 9, -1, -1}, {2, -1, -1, -1}, {1, -1, -1, -1}};
			const int now = Get<int8_t>(ped + kPedGunSlot);
			bool found_now = false;
			int first = -1;
			for (const int slot : kHeld[pocket])
			{
				if (slot < 0)
					break;
				if (slot == now)
				{
					found_now = true;
					continue;
				}
				if (!SlotFull(ped, slot))
					continue;
				if (found_now)
					return slot;
				if (first < 0)
					first = slot;
			}
			return found_now ? 0 : first; // the last of them goes back in: bare hands
		}

		void Pockets(uint32_t ped)
		{
			const bool grip = g.in.hand[1].grip > (g.grip_was[1] ? 0.4f : 0.65f);
			const bool now = grip && !g.grip_was[1];
			g.grip_was[1] = grip;
			if (!s_set.pockets || !HandSeen(1))
				return;
			const Pocket at = PocketAt(FromHead(1));
			const int slot = at != kNowhere ? PocketSlot(ped, at) : -1;
			if (at != g.near_pocket)
			{
				g.near_pocket = at;
				if (slot > 0)
					s_host->buzz(1, 0.25f, 0.02f);
			}
			if (now && slot >= 0 && !g.trigger_held)
			{
				g.want_slot = slot;
				s_host->buzz(1, 0.6f, 0.05f);
				if (s_dev_on)
					Log("pocket %d: slot %d", at, slot);
			}
		}

		/// The set of guns he can have from the start: what's missing or empty comes back, one at a time.
		void Arsenal(uint32_t ped)
		{
			if (!s_set.guns || g.scene != Scene::Foot || ++g.arsenal_wait < 45 || !(Get<float>(ped + kPedHealth) > 0))
				return;
			struct Gun
			{
				uint8_t slot, type;
				uint16_t model, shots;
			};
			static constexpr Gun kSet[] = {{1, 6, 264, 1}, {3, 17, 274, 170}, {4, 19, 277, 64}, {5, 23, 282, 600}, {6, 26, 280, 600}, {8, 28, 285, 50}, {2, 12, 270, 12}};
			for (const Gun& gun : kSet)
			{
				if (SlotFull(ped, gun.slot))
					continue;
				if (Call* c = Queue(0x002ED800, kCallOther))
					c->a[0] = gun.model, c->a[1] = 1;
				Queue(0x002E91B0, kCallOther);
				if (Call* c = Queue(0x001B4B00, kCallOther))
					c->a[0] = ped, c->a[1] = gun.type, c->a[2] = gun.shots;
				g.arsenal_wait = 0;
				return;
			}
		}

		/// The hands in the car: on the wheel, on a gun, or at the radio.
		void Dashboard(uint32_t ped)
		{
			const auto place = [&](int h) {
				const Hand& hand = g.in.hand[h];
				const float d[3] = {hand.pos[0] - g.head_from.x, hand.pos[1] - g.head_from.y, hand.pos[2] - g.head_from.z};
				return Heading(-g.head_yaw_from) * FromXr(d);
			};
			const V3 middle{0, 0.42f, -0.36f}, up{0, 0.42f, 0.9f}; // of the wheel, from the eyes; its face leans away at the top
			const bool bike = Get<uint32_t>(g.car + 0x2D4) == 5;
			float turn = 0;
			int held = 0;
			for (int h = 0; h < 2; h++)
			{
				const bool grip = g.in.hand[h].grip > (g.grip_was[h] ? 0.4f : 0.65f);
				const bool now = grip && !g.grip_was[h];
				g.grip_was[h] = grip;
				if (!HandSeen(h))
				{
					g.wheel[h] = false;
					continue;
				}
				const V3 p = place(h) - middle;
				const float angle = std::atan2(Dot(p, up), p.x);
				if (now && s_set.wheel && !bike && Length(p) < 0.42f)
				{
					g.wheel[h] = true;
					g.wheel_from[h] = angle;
					g.wheel_kept = g.wheel_turn;
					for (int o = 0; o < 2; o++)
					{
						if (o != h && g.wheel[o])
						{
							const V3 q = place(o) - middle;
							g.wheel_from[o] = std::atan2(Dot(q, up), q.x);
						}
					}
					s_host->buzz(h, 0.3f, 0.03f);
				}
				else if (now && h == 1 && s_set.drive_by)
				{
					for (const int slot : {5, 3, 6, 4, 7})
					{
						if (SlotFull(ped, slot) && HandGun(GunType(SlotGun(ped, slot))))
						{
							g.want_slot = slot;
							g.car_gun = true;
							g.trigger_held = true; // the gas becomes the trigger at its next pull
							s_host->buzz(1, 0.6f, 0.05f);
							break;
						}
					}
				}
				if (!grip)
				{
					g.wheel[h] = false;
					if (h == 1 && g.car_gun)
					{
						g.car_gun = false;
						g.put_away = true;
					}
				}
				if (g.wheel[h])
				{
					// Past a whole turn of the arm the hand has slipped: keep the nearer way round.
					turn += Wrap(g.wheel_from[h] - angle);
					held++;
				}
			}
			if (held)
				g.wheel_turn = std::clamp(g.wheel_kept + turn / static_cast<float>(held), -1.9f, 1.9f);
			else
				g.wheel_turn *= 0.8f; // let go, it runs back
			s_wheel_held.store(held > 0, std::memory_order_relaxed);
			s_steer.store(std::clamp(g.wheel_turn / 1.7f, -1.0f, 1.0f), std::memory_order_relaxed);
			s_car_gun.store(g.car_gun, std::memory_order_relaxed);

			float lean = 0;
			if (bike && s_set.lean)
			{
				const float d[3] = {g.in.head_pos[0] - g.head_from.x, 0, g.in.head_pos[2] - g.head_from.z};
				const float x = (Heading(-g.head_yaw_from) * FromXr(d)).x;
				lean = std::abs(x) > 0.03f ? std::clamp((x - std::copysign(0.03f, x)) / 0.17f, -1.0f, 1.0f) : 0.0f;
			}
			s_lean.store(lean, std::memory_order_relaxed);

			if (s_set.radio && !bike && HandSeen(1) && !g.wheel[1] && !g.car_gun)
			{
				const float far = Length(place(1) - V3{0.38f, 0.62f, -0.38f});
				if (far < 0.13f && !g.radio_touched)
				{
					g.radio_touched = true;
					s_radio.store(5, std::memory_order_relaxed);
					s_host->buzz(1, 0.5f, 0.04f);
				}
				else if (far > 0.19f)
					g.radio_touched = false;
			}
		}

		/// The rifle is at the eye: near it, along the look.
		void Scope()
		{
			const bool could = s_set.scope && g.scene == Scene::Foot && Rifle(g.gun_type) && HandSeen(1);
			bool on = false;
			if (could)
			{
				const V3 p = FromHead(1);
				const float along = Dot(FromXrTurn(g.in.head_quat).f, FromXrTurn(g.in.hand[1].quat).f);
				on = Length(p) < (g.scope ? 0.42f : 0.32f) && p.y > 0.02f && along > (g.scope ? 0.75f : 0.85f);
			}
			if (on != g.scope)
			{
				g.scope = on;
				s_scoped.store(on, std::memory_order_relaxed);
				g.scope_fresh = true;
				s_host->buzz(1, 0.3f, 0.03f);
				s_host->hud(on ? Hud::Usual : Hud::All);
				if (s_dev_on)
					Log("scope %s", on ? "on" : "off");
			}
			if (!on)
				return;
			if (const float y = g.in.hand[1].stick[1]; std::abs(y) > 0.3f)
				g.zoom = std::clamp(g.zoom * (1 + y * kStep * 1.5f), 2.5f, 14.0f);
			Basis turn = Heading(g.heading - g.head_yaw_from) * FromXrTurn(g.in.hand[1].quat);
			// The other hand under the barrel steadies it more.
			const float ease = g.in.hand[0].active && g.in.hand[0].grip > 0.5f ? 0.05f : 0.12f;
			const V3 f = g.scope_fresh ? turn.f : Unit(g.scope_look.f + (turn.f - g.scope_look.f) * ease);
			g.scope_fresh = false;
			const V3 r = Unit(Cross(f, {0, 0, 1}));
			g.scope_look = {r, f, Cross(r, f)};
		}

		void ReadSettings();

		void Step()
		{
			const Scene now = SceneNow();
			const uint32_t ped = Get<uint32_t>(kPlayer);
			if (now != g.scene)
			{
				if (now == Scene::Foot)
				{
					// Out of the car, or back from a scene: go on looking the way Tommy does.
					g.heading = HeadingOf(Get<V3>(ped + 0x10));
					if (g.scene == Scene::Car)
						g.heading = HeadingOf(Get<V3>(kCamera + 0x10));
					Calibrate();
				}
				else if (now == Scene::Car)
				{
					g.car = Get<uint32_t>(ped + kPedCar);
					g.seat_known = false;
					g.seat_wait = 0;
					Calibrate();
				}
				Log("scene %d (camera mode %d)", static_cast<int>(now), Get<int16_t>(kCamMode + kCamSize * Get<uint8_t>(kActiveCam)));
				g.scene_before = g.scene;
				g.scene = now;
				g.actor_fresh = true;
				g.actor_head = false;
				g.drawn = false;
				g.car_gun = g.armed = false;
				g.wheel[0] = g.wheel[1] = false;
				g.want_slot = now == Scene::Foot && g.scene_before == Scene::Car ? Get<int8_t>(ped + kPedGunSlot) : -1;
				if (g.want_slot == 0)
					g.want_slot = -1;
				g.put_away = now == Scene::Car;
				s_car_gun.store(false, std::memory_order_relaxed);
				s_wheel_held.store(false, std::memory_order_relaxed);
			}
			g.kick = std::max(0.0f, g.kick - kStep * 6.0f);
			if (++g.steps % 60 == 0)
				ReadSettings();
			if (s_dev_on)
			{
				// How long the game stands still.
				if (g.pictures != g.pictures_were && g.no_picture > 5)
					Log("the game stood still for %u vsyncs, up to script frame %u", g.no_picture, s_dev_frame);
				g.no_picture = g.pictures != g.pictures_were ? 0 : g.no_picture + 1;
				g.pictures_were = g.pictures;
			}
			{
				const uint32_t gun = Pointer(ped) ? GunNow(ped) : 0;
				g.gun_type = gun ? GunType(gun) : 0;
				s_gun_in_hand.store(Ours(g.gun_type) && (s_set.throwing || !Thrown(g.gun_type)), std::memory_order_relaxed);
				s_photo.store(g.gun_type == kPhotoCamera, std::memory_order_relaxed);
			}
			for (int h = 0; h < 2; h++)
			{
				g.swing_wait[h] = std::max(0.0f, g.swing_wait[h] - kStep);
				V3 p = FromXr(g.in.hand[h].pos);
				const Basis t = FromXrTurn(g.in.hand[h].quat);
				if (h == 1 && g.gun_type >= 2 && g.gun_type <= kChainsaw)
					p = p + t.u * 0.55f; // the end of the bat
				else if (g.gun_type <= 1)
					p = p + t.f * 0.06f;
				if (g.in.hand[h].active)
					g.trail[h].Add(p);
				else
					g.trail[h].count = 0;
			}
			s_scene.store(static_cast<int>(now), std::memory_order_release);
			Scope();
			if (now == Scene::Flat)
				return;
			if (now == Scene::Cut)
				FollowActor();
			if (now == Scene::Foot)
			{
				Pockets(ped);
				if (const int slot = Get<int8_t>(ped + kPedGunSlot); slot != g.slot_was)
				{
					s_host->buzz(1, 0.4f, 0.03f); // something else in the hand
					g.slot_was = slot;
				}
			}
			if (now == Scene::Car)
			{
				const uint32_t car = Get<uint32_t>(ped + kPedCar);
				if (car != g.car)
				{
					g.car = car;
					g.seat_known = false;
					g.seat_wait = 0;
				}
				// Tommy's place in the car, once he sits still in it: from then on it doesn't lag behind the car.
				if (!g.seat_known)
				{
					const V3 seat = GetBasis(car).In(Get<V3>(ped + 0x30) - Get<V3>(car + 0x30));
					g.seat_wait = Length(seat - g.seat) < 0.03f ? g.seat_wait + 1 : 0;
					g.seat = seat;
					g.seat_known = g.seat_wait > 20;
				}
			}
			if (now == Scene::Car && s_dev_trace)
			{
				const Basis c = GetBasis(g.car);
				const V3 at = Get<V3>(g.car + 0x30), v = Get<V3>(g.car + 0x6C);
				Log("TRACE %u %.3f %.3f %.3f %.4f %.4f %.4f %.3f", g.steps, at.x, at.y, at.z, HeadingOf(c.f), c.f.z, c.r.z, Length(v) * 180.0f);
			}
			// Leaning is the head's own; walking about the room isn't Tommy's.
			const float most = 0.45f;
			const float dx = g.in.head_pos[0] - g.head_from.x, dz = g.in.head_pos[2] - g.head_from.z;
			if (const float d = std::hypot(dx, dz); d > most)
			{
				g.head_from.x += dx * (1 - most / d);
				g.head_from.z += dz * (1 - most / d);
			}
			g.head_from.y = std::max(g.head_from.y, g.in.head_pos[1] - 0.25f);
			if (now == Scene::Car)
			{
				Dashboard(ped);
				s_car_speed.store(Length(Get<V3>(g.car + 0x6C)) * 50.0f, std::memory_order_relaxed);
			}

			float stick = g.in.hands_valid && g.in.hand[1].active ? g.in.hand[1].stick[0] : 0.0f;
			if (stick == 0.0f)
				stick = s_pad_turn.load(std::memory_order_relaxed);
			if (g.scope && std::abs(stick) < 0.35f)
				stick = 0;
			const bool turning = now == Scene::Foot && s_set.comfort && s_set.smooth_turn && std::abs(stick) > 0.25f;
			g.narrow += ((turning ? 1.0f : 0.0f) - g.narrow) * 0.12f;
			if (now == Scene::Foot && s_set.turn_body && g.drawn && HandSeen(1))
			{
				// Standing, he turns after the head once it looks well past his shoulder; with a gun up, right away.
				const float look = HeadingOf(g.look.f), off = std::abs(Wrap(look - Get<float>(ped + 0x388)));
				const bool still = std::hypot(g.in.hand[0].stick[0], g.in.hand[0].stick[1]) < 0.15f;
				if (still && (off > 0.9f || (off > 0.25f && (g.trigger_held || g.swinging[1]))))
					g.turn_to = true;
				if (off < 0.1f || !still)
					g.turn_to = false;
				if (g.turn_to)
					Put(ped + 0x38C, look);
			}
			if (now == Scene::Foot || now == Scene::Cut)
			{
				if (s_set.smooth_turn)
				{
					const float a = std::abs(stick);
					if (a > 0.2f)
						g.heading = Wrap(g.heading - std::copysign((a - 0.2f) / 0.8f, stick) * s_set.turn_speed * kPi / 180.0f * kStep);
				}
				else if (std::abs(stick) < 0.4f)
					g.snap_armed = true;
				else if (g.snap_armed && std::abs(stick) > 0.7f)
				{
					g.snap_armed = false;
					g.heading = Wrap(g.heading - std::copysign(s_set.snap * kPi / 180.0f, stick));
				}
			}
		}

		/// The game's camera is done for this picture: Tommy's eyes in its place.
		void TakeCamera(Regs& r)
		{
			g.gp = r.get(28);
			if (r.get(17) != kCamera || g.scene == Scene::Flat || SceneNow() != g.scene || !g.calibrated)
				return;
			const uint32_t ped = Get<uint32_t>(kPlayer);
			Cushion();
			const Room room = RoomNow(ped);
			const Basis look = g.scope ? g.scope_look : room.turn * FromXrTurn(g.in.head_quat);
			const V3 eye = room.PlaceFrom(g.in.head_pos, g.head_from);
			if (!Finite(eye) || !Finite(look.r) || !Finite(look.f) || !Finite(look.u))
				return;
			Put(kCamera, look.r * -1.0f);
			Put(kCamera + 0x10, look.f);
			Put(kCamera + 0x20, look.u);
			Put(kCamera + 0x30, eye);
			g.drawn = true;
			g.eye = eye;
			g.look = look;
			for (int h = 0; h < 2; h++)
			{
				g.hand_seen[h] = HandSeen(h);
				if (g.hand_seen[h])
					HandNow(room, h, g.hand_at[h], g.hand_turn[h]);
			}
			// The left stick walks where the head looks.
			if (g.scene != Scene::Cut && std::hypot(look.f.x, look.f.y) > 0.05f)
				Put(kCameraHeading, std::atan2(look.f.x, look.f.y));
			float tan_h = s_set.lens > 0.1f ? s_set.lens : std::clamp(g.in.view_tan > 0.1f ? g.in.view_tan : 1.2f, 0.7f, 1.5f);
			tan_h += (std::min(tan_h, 0.7f) - tan_h) * g.narrow;
			float shown = tan_h;
			if (g.scope)
			{
				// A round window before the eyes, and through it the city, so many times nearer.
				tan_h = 0.55f;
				shown = tan_h / g.zoom;
			}
			// This is just before the game works out, from its camera and its lens, what is in view: after that it would leave out
			// whatever its own camera, still turning after Tommy, wasn't pointed at. The lens is on the stack for the call after.
			const float degrees = 2.0f * std::atan(shown) * 180.0f / kPi;
			Put(r.get(29) + 0x3B0, degrees);
			Put(g.gp - 0x7908, degrees);
			if (s_dev_on && g.scope && g.pictures % 15 == 0)
				Log("scope: %.1f times, %.1f degrees", g.zoom, 2.0f * std::atan(shown) * 180.0f / kPi);
			g.pictures++;
			// Drawn now, seen when the game puts it on the display: two buffers, turn about.
			const uint32_t next = Get<uint32_t>(g.gp - 0x5D4) & 1;
			if (g.waiting_count == 2)
				g.waiting[0] = g.waiting[--g.waiting_count];
			g.waiting[g.waiting_count] = {g.in.serial, tan_h, g.waiting_count ? next ^ 1 : next};
			g.waiting_count++;
		}

		/// The display turns to the other buffer: the picture there was drawn for this head.
		void Shown(uint32_t buffer)
		{
			if (g.waiting_count && g.waiting[0].buffer != (buffer & 1)) // one that was never shown
				g.waiting[0] = g.waiting[--g.waiting_count];
			if (!g.waiting_count)
				return;
			const State::Picture p = g.waiting[0];
			g.waiting[0] = g.waiting[--g.waiting_count];
			s_host->drew(p.serial, p.tan_h, p.tan_h * 0.75f);
		}

		// ---- the driver ----

		void ReadSettings()
		{
			s_set.smooth_turn = Setting("smooth_turn", 1) != 0 && Setting("snap_turn", 0) == 0;
			s_set.turn_speed = std::clamp(Setting("turn_speed", 130), 30.0f, 360.0f);
			s_set.snap = std::clamp(Setting("snap_degrees", 30), 10.0f, 90.0f);
			s_set.eye_height = std::clamp(Setting("eye_height", 0.68f), 0.2f, 1.2f);
			s_set.lens = Setting("lens_tan", 0);
			s_set.trails = Setting("trails", 0) != 0;
			s_set.body = Setting("body", 1) != 0;
			s_set.arms = Setting("arms", 1) != 0;
			s_set.aim_help = std::clamp(Setting("aim_help", Setting("easy_aim", 0) != 0 ? 25 : 14), 0.0f, 45.0f);
			const auto on = [](const char* key, bool fallback) { return Setting(key, fallback ? 1.0f : 0.0f) != 0; };
			s_set.guns = on("guns", false);
			s_set.scope = on("scope", true);
			s_set.two_hands = on("two_hands", true);
			s_set.throwing = on("throwing", true);
			s_set.melee = on("melee", true);
			s_set.pockets = on("holsters", true);
			s_set.drive_by = on("drive_by", true);
			s_set.wheel = on("hand_steering", true);
			s_set.lean = on("bike_lean", true);
			s_set.radio = on("touch_radio", true);
			s_set.dot = on("aim_dot", true);
			s_set.turn_body = on("turn_body", true);
			s_set.glare = on("glare", false);
			s_set.watch = on("watch_display", false);
			s_set.comfort = on("comfort_view", false);
			s_set.scenes = on("first_person_scenes", true);
			for (const uint32_t ring : kFlares)
				Put<int16_t>(ring, s_set.glare ? 1 : 0);
			s_set.grip_back = std::clamp(Setting("grip_back", 0.09f), -0.2f, 0.3f);
			s_set.grip_down = std::clamp(Setting("grip_down", 0.03f), -0.2f, 0.3f);
		}

		bool Arm(const Host* host)
		{
			s_host = host;
			// Still coming in from the disc? This is near the end of the code. (Zero: a state saved with the change in.)
			if (const uint32_t late = Get<uint32_t>(0x0041E7A8); (late != 0x0C099714 && late != 0) || Get<uint32_t>(0x002485DC) != 0x0C04C930)
				return false;
			g = {};
			DevLoad();
			ReadSettings();
			bool ok = host->hook(0x002485D4, 0x0C091AA8, kSetFov) && host->hook(0x003AEA48, Get<uint32_t>(0x003AEA48), kNearPlane) &&
			          host->hook(0x001B2D34, 0x0C098BEC, kDrawPed) && host->hook(0x001D14A0, 0x27BDFF80, kPlayerThinks);
			for (const uint32_t pc : {0x00155554u, 0x00155600u, 0x00155680u, 0x00155A58u, 0x00155C8Cu, 0x00151108u, 0x001512A0u})
				ok = ok && host->hook(pc, 0x0C0AB6A4, kBullet);
			ok = ok && host->hook(0x00150414, 0x1040002C, kRocketMuzzle) && host->hook(0x00149F78, 0x27A40100, kRocketTurn) &&
			     host->hook(0x0014A194, 0xE4F5006C, kThrowSpeed) && host->hook(0x001500C4, 0x8E250000, kFlame) &&
			     host->hook(0x00277A8C, 0x0C09DCB0, kHudStart) && host->hook(0x00277A94, 0x3C01005C, kHudEnd) &&
			     host->hook(0x00350690, 0x08077680, kDrawActor) && host->hook(0x00277320, 0x0C092B74, kWideBars) &&
			     host->hook(0x003BC064, 0x8F83FA2C, kShown);
			// Crossing to the other island: no loading picture and no wait; the game goes on, and the buildings come in as they
			// are read. Only the ground he is about to stand on is still waited for, and that alone.
			if (Setting("island_stop", 0) == 0)
			{
				static constexpr uint32_t kWords[][3] = {{0x002ED22C, 0x0C09DFE0, 0}, {0x002ED234, 0x0C09DFE0, 0}, {0x002ED390, 0x0C09E130, 0},
					{0x002ED4B8, 0x0C0BA46C, 0}, {0x0041E788, 0x0000282D, 0x24050008}, {0x0041E7A8, 0x0C099714, 0}, {0x0041E7BC, 0x0000202D, 0x24040001}};
				for (const auto& w : kWords)
					ok = ok && host->code(w[0], w[1], w[2]);
			}
			if (std::any_of(s_dev.begin(), s_dev.end(), [](const DevLine& d) { return d.key == "want"; }))
				ok = ok && host->hook(0x002ED800, 0x27BDFFA0, kWanted);
			// How far things are drawn goes by the lens, 70 degrees over its width: made for a zoom, it takes a third off for a
			// headset's view. The city is drawn this much farther than on a television instead (the game's own limit is 2).
			{
				const float times = std::clamp(Setting("draw_distance", 1.2f), 0.6f, 2.0f);
				const float lens = 2.0f * std::atan(1.28f) * 180.0f / kPi;
				ok = ok && host->code(0x002486BC, 0x3C02428C, 0x3C020000u | (std::bit_cast<uint32_t>(times * lens) >> 16));
			}
			// Houses are loaded 80 m around him whichever way he faces, and farther ones only once they're looked at: too late for a
			// head that turns. 200 m, and four and a half squares of the map in place of three; there's room with 128 MB.
			if (s_host->ram_size > 0x02000000)
				ok = ok && host->code(0x002EE154, 0x3C0342A0, 0x3C034348) && host->code(0x002EE3D0, 0x2861000A, 0x28610015);
			if (std::any_of(s_dev.begin(), s_dev.end(), [](const DevLine& d) { return d.key == "bike"; }))
				ok = ok && host->code(0x0027F010, 0x0C05D0B0, 0x0C0E8558); // the game's vehicle cheat makes a bike
			// The last picture is laid over each one, tinted: the game's glow, and its trails. Of this picture itself, only
			// the glow is left.
			if (!s_set.trails)
				ok = ok && host->hook(0x003D0858, 0x30420001, kGlowSource);
			host->hud(Hud::All);
			return ok;
		}

		void Disarm()
		{
			s_scene.store(0, std::memory_order_release);
			for (const uint32_t ring : kFlares)
				Put<int16_t>(ring, 1);
		}

		/// The left wrist is held up and looked at.
		bool WatchSeen()
		{
			if (!HandSeen(0))
				return true;
			const float d[3] = {g.in.hand[0].pos[0] - g.in.head_pos[0], g.in.hand[0].pos[1] - g.in.head_pos[1], g.in.hand[0].pos[2] - g.in.head_pos[2]};
			const V3 to = FromXr(d);
			return Length(to) < 0.6f && Dot(Unit(to), FromXrTurn(g.in.head_quat).f) > 0.88f;
		}

		/// The game's display (map, money, health, the scope's rim) is about to be drawn, or has been.
		void Display(bool start, Regs& r)
		{
			const uint32_t mode = kCamMode + kCamSize * Get<uint8_t>(kActiveCam);
			if (!start)
			{
				if (g.kept_mode >= 0)
					Put<int16_t>(mode, static_cast<int16_t>(g.kept_mode));
				g.kept_mode = -1;
			}
			else if (g.scope)
			{
				g.kept_mode = Get<int16_t>(mode);
				Put<int16_t>(mode, 7);
			}
			else if (g.scene != Scene::Flat && g.scene != Scene::Cut && s_set.watch && !WatchSeen())
				r.jump = r.pc + 8;
		}

		void Vsync(const Input& in)
		{
			g.in = in;
			if (s_dev_on)
				DevStep(g.in);
			Step();
		}

		void Hit(int id, Regs& r)
		{
			switch (id)
			{
				case kSetFov:
					TakeCamera(r);
					break;
				case kNearPlane:
					if (g.scene != Scene::Flat)
						r.setf(12, 0.08f);
					break;
				case kDrawPed:
					if (r.get(18) == Get<uint32_t>(kPlayer))
						DressTommy(r.get(18));
					break;
				case kPlayerThinks:
					PlayerThinks(r);
					break;
				case kGlowSource:
					if (r.get(17) == Get<uint32_t>(r.get(28) - 0x6EC) && g.scene != Scene::Flat)
						r.set(2, r.get(2) ^ 1);
					break;
				case kBullet:
					AimBullet(r);
					break;
				case kRocketMuzzle:
				case kRocketTurn:
				case kThrowSpeed:
				case kFlame:
					AimOther(id, r);
					break;
				case kDrawActor:
					DressActor(r.get(4));
					break;
				case kWanted:
				{
					const uint32_t ra = r.get(31);
					if (ra == 0x29CC50 || ra == 0x29CEEC || ra == 0x29E0C8)
					{
						const uint32_t gp = r.get(28), info = 0x00699B00 + 16 * r.get(4);
						Log("WANT model %u step %u state %x %x %x %x asked %d used %u channel %u %u", r.get(4), g.steps, Get<uint32_t>(info), Get<uint32_t>(info + 4),
							Get<uint32_t>(info + 8), Get<uint32_t>(info + 12), Get<int32_t>(gp - 0xBC0), Get<uint32_t>(gp - 0xBBC), Get<uint32_t>(0x006B28F0),
							Get<uint32_t>(0x006B28F0 + 56));
					}
					break;
				}
				case kShown:
					Shown(Get<uint32_t>(r.get(28) - 0x5D4));
					break;
				case kWideBars:
					if (g.scene == Scene::Cut) // no black bars across the eyes
						r.jump = r.pc + 8;
					break;
				case kHudStart:
				case kHudEnd:
					Display(id == kHudStart, r);
					break;
			}
		}

		void PadNow(Pad& pad, const Input& given)
		{
			const Scene scene = static_cast<Scene>(s_scene.load(std::memory_order_acquire));
			Input in = given;
			if (s_dev_on)
			{
				std::lock_guard lock(s_dev_mutex);
				in = s_dev_input;
			}
			if (scene == Scene::Flat || scene == Scene::Cut)
			{
				s_pad_turn.store(0, std::memory_order_relaxed);
				if (s_dev_on && (in.buttons & kA))
					pad.b[kCross] = 1;
				return; // menus and scenes: the app's own buttons
			}
			if (!in.hands_valid || !(in.hand[0].active || in.hand[1].active))
			{
				// A paired gamepad: the right stick turns on foot, the rest is the game's.
				if (scene == Scene::Foot)
				{
					s_pad_turn.store(pad.rx, std::memory_order_relaxed);
					pad.rx = pad.ry = 0;
				}
				return;
			}
			s_pad_turn.store(0, std::memory_order_relaxed);
			const Hand &l = in.hand[0], &r = in.hand[1];
			Pad out;
			out.b[kStart] = pad.b[kStart];
			out.b[kSelect] = pad.b[kSelect];
			out.lx = l.stick[0];
			out.ly = -l.stick[1];
			const auto on = [&](uint32_t button) { return (in.buttons & button) ? 1.0f : 0.0f; };
			out.b[kTriangle] = on(kY);
			if (scene == Scene::Foot)
			{
				// A gun fires from the hand (PlayerThinks); a fist, a bat or a bottle is the game's own move.
				out.b[kCircle] = r.trigger > 0.4f && !s_gun_in_hand.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
				// The buttons that go together are on one hand, in the places the game's own controller has them.
				out.b[kCross] = l.trigger > 0.3f ? 1.0f : on(kA); // run; the trigger leaves the thumb its stick
				out.b[kSquare] = on(kB);                        // jump
				out.b[kL3] = l.stick_click ? 1.0f : 0.0f;       // crouch
				out.b[kL1] = on(kX);                            // the phone
				if (!s_scoped.load(std::memory_order_relaxed)) // the zoom's then
				{
					// What he holds next: the right stick clicked, or down; up is the one before. (It turns him sideways.)
					const bool upright = std::abs(r.stick[1]) > 0.6f && std::abs(r.stick[1]) > 1.3f * std::abs(r.stick[0]);
					out.b[kR2] = r.stick_click || (upright && r.stick[1] < 0) ? 1.0f : 0.0f;
					out.b[kL2] = upright && r.stick[1] > 0 ? 1.0f : 0.0f;
				}
				if (s_photo.load(std::memory_order_relaxed))
					out.b[kR1] = l.grip > 0.5f ? 1.0f : 0.0f; // the camera up to the eye
			}
			else
			{
				// The game's buttons are felt for how hard they are pressed, and these are only down or up: the gas and the
				// brake come on over a moment, as a foot does.
				const auto t = std::chrono::steady_clock::now();
				const float dt = std::clamp(std::chrono::duration<float>(t - s_pedal_time).count(), 0.0f, 0.1f);
				s_pedal_time = t;
				s_gas = on(kA) > 0 ? std::min(1.0f, std::max(s_gas, 0.5f) + dt / 2.4f) : 0.0f;
				s_brake = on(kB) > 0 ? std::min(1.0f, std::max(s_brake, 0.45f) + dt / 0.8f) : 0.0f;
				out.b[kCross] = s_gas;
				out.b[kSquare] = s_brake; // and back
				// The handbrake; with a gun out the right trigger fires it, and the left one brakes.
				const bool handbrake = (r.trigger > 0.3f && !s_car_gun.load(std::memory_order_relaxed)) || l.trigger > 0.3f;
				out.b[kR1] = handbrake ? 1.0f : 0.0f;
				// The stick's own middle is dead, and the rest runs from nothing; the game squares it. A held wheel turns the
				// wheels as far as it is turned. Neither turns them farther than the road will take at this speed, but for a
				// slide on the handbrake.
				float turn = 0;
				if (const float a = std::abs(l.stick[0]); a > 0.12f)
					turn = std::copysign(std::min(1.0f, (a - 0.12f) / 0.83f), l.stick[0]);
				else if (s_wheel_held.load(std::memory_order_relaxed))
				{
					const float w = s_steer.load(std::memory_order_relaxed);
					turn = std::copysign(std::sqrt(std::max(0.0f, std::abs(w) - 0.015f)), w);
				}
				else
					turn = s_lean.load(std::memory_order_relaxed);
				const float speed = s_car_speed.load(std::memory_order_relaxed);
				out.lx = turn * (handbrake ? 1.0f : std::clamp(13.0f / std::max(speed, 1.0f), 0.4f, 1.0f));
				out.b[kL3] = l.stick_click ? 1.0f : 0.0f; // horn
				out.b[kL1] = on(kX);               // radio
				if (const int left = s_radio.load(std::memory_order_relaxed); left > 0)
				{
					s_radio.store(left - 1, std::memory_order_relaxed);
					out.b[kL1] = 1;
				}
				out.b[kR3] = r.stick_click ? 1.0f : 0.0f; // the car's own job
				out.ry = -r.stick[1];              // a bike's or a boat's trim
			}
			pad = out;
		}

		const Game s_game = {kVersion, "ViceCity", 0, Arm, Disarm, Vsync, Hit, PadNow};
	}

	const Game* ViceCity()
	{
		return &s_game;
	}
}

#ifdef PSXR_GAME_DRIVER_ALONE
extern "C" __attribute__((visibility("default"))) const VR::GameDriver::Game* PsxrGameDriver()
{
	return VR::GameDriver::Games::ViceCity();
}
#endif
