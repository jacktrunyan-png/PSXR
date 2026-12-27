// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0

// PSXR: Grand Theft Auto: Vice City (SLUS-20552, 4.00) in first person: Tommy's eyes on foot and in the driver's seat,
// turned and moved with the head; the headset's controllers walk, drive and aim. Original code; the addresses are the
// game's own, found by watching it run.

#include "VR/GameDriver.h"

#include <algorithm>
#include <atomic>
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
		constexpr uint32_t kPedClump = 0x44, kPedState = 0x258, kPedHealth = 0x368, kPedGuns = 0x41C, kPedGunSlot = 0x518, kGunSize = 0x18;
		constexpr uint32_t kGunInfo = 0x004DFCA0, kGunInfoSize = 100; // its way of firing, range, rate, ...; muzzle at +0x28
		constexpr uint32_t kFireGun = 0x00158700; // (gun, who, muzzle)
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
			kRuger = 27,
			kSniper = 28,
			kLaserSniper = 29,
			kRocket = 30,
			kFlamer = 31,
			kM60 = 32,
			kMinigun = 33,
		};
		bool HandGun(uint32_t type) { return (type >= kColt && type <= kRuger) || type == kM60 || type == kMinigun; }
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
		};

		// ---- what is going on ----

		enum class Scene
		{
			Flat, // the game's own camera, on the screen
			Foot,
			Car,
		};

		struct State
		{
			Input in;
			Scene scene = Scene::Flat;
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
			uint32_t pictures = 0;

			// As the last picture took them: Tommy's body is drawn to match.
			bool drawn = false;
			V3 eye;
			Basis look;
			bool hand_seen[2] = {};
			V3 hand_at[2];
			Basis hand_turn[2];

			// Shooting.
			bool firing = false; // the game's own routine is running, called from here
			uint32_t kept_a0 = 0, kept_ra = 0, kept_ignore = 0, kept_gun = 0;
			int kept_ammo = 0;
			V3 shot_from, shot_to;
			uint32_t shot_at = 0; // who
			bool trigger_held = false;
			uint32_t next_shot = 0; // the game's clock, ms
			float kick = 0;         // the gun's jump, 1 fading to 0
			uint32_t random = 1;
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
		};
		Settings s_set;

		// What the libretro thread needs.
		std::atomic<int> s_scene{0};
		std::atomic<float> s_pad_turn{0};
		std::atomic<bool> s_gun_in_hand{false};

		// ---- development: a script of the hands and head (PSXR_DEV_HANDS=file) ----

		struct DevLine
		{
			uint32_t frame;
			std::string key;
			float v[6];
		};
		std::vector<DevLine> s_dev;
		bool s_dev_on = false;
		uint32_t s_dev_frame = 0;
		std::mutex s_dev_mutex;
		Input s_dev_input;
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
			s_dev_on = false;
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
				else if (k == "btn")
					s_dev_input.buttons = static_cast<uint32_t>(d.v[0]);
				else if (k == "head" || k == "lp" || k == "rp")
					std::memcpy(s_dev_place[k == "head" ? 0 : k == "lp" ? 1 : 2], d.v, sizeof(float) * 5);
				else if (k == "poke") // address (hex digits as decimal are awkward: high and low halves), value
					Put<uint32_t>((static_cast<uint32_t>(d.v[0]) << 16) + static_cast<uint32_t>(d.v[1]),
						(static_cast<uint32_t>(d.v[2]) << 16) + static_cast<uint32_t>(d.v[3]));
				else if (k == "pokef")
					Put<float>((static_cast<uint32_t>(d.v[0]) << 16) + static_cast<uint32_t>(d.v[1]), d.v[2]);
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
			out.view_tan = in.view_tan;
			out.head_valid = true;
			in = out;
		}

		// ---- where the eyes are ----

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
				case 0:
				case 15: // a scripted shot
				case 17: // a cutscene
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

		Room RoomNow(uint32_t ped)
		{
			Room room;
			if (g.scene == Scene::Car)
			{
				const Basis car = GetBasis(g.car);
				const V3 seat = g.seat_known ? g.seat : car.In(Get<V3>(ped + 0x30) - Get<V3>(g.car + 0x30));
				room.turn = car * Heading(-g.head_yaw_from);
				room.eye = Get<V3>(g.car + 0x30) + car * (seat + V3{0, 0.12f, 0.62f});
			}
			else
			{
				room.turn = Heading(g.heading - g.head_yaw_from);
				room.eye = Get<V3>(ped + 0x30) + V3{0, 0, s_set.eye_height};
			}
			return room;
		}

		/// A hand in the world: where its wrist is; forward along the pointing line, right, up.
		void HandNow(const Room& room, int h, V3& at, Basis& turn)
		{
			const Hand& hand = g.in.hand[h];
			turn = room.turn * FromXrTurn(hand.quat);
			at = room.PlaceFrom(hand.pos, g.head_from) - turn.f * s_set.grip_back - turn.u * s_set.grip_down;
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
			if (!g.drawn || g.scene == Scene::Flat || !b.Read(ped))
				return;
			if (!s_set.body)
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

		// ---- shooting ----

		uint32_t GunType(uint32_t gun) { return Get<uint32_t>(gun); }
		uint32_t GunNow(uint32_t ped)
		{
			const int slot = Get<int8_t>(ped + kPedGunSlot);
			return slot >= 0 && slot < 10 ? ped + kPedGuns + kGunSize * static_cast<uint32_t>(slot) : 0;
		}

		/// Who the line comes nearest to, and where on them: in front, in range, no more than aim_help off.
		uint32_t FindTarget(uint32_t me, uint32_t gp, V3 from, V3 dir, float range, V3& point)
		{
			const uint32_t pool = Get<uint32_t>(gp + static_cast<uint32_t>(kGpPeds));
			if (!Pointer(pool) || s_set.aim_help <= 0)
				return 0;
			const uint32_t first = Get<uint32_t>(pool), flags = Get<uint32_t>(pool + 4), count = Get<uint32_t>(pool + 8);
			if (!Pointer(first) || flags < 0x100000 || count > 400)
				return 0;
			uint32_t best = 0;
			float best_off = s_set.aim_help * kPi / 180.0f;
			for (uint32_t i = 0; i < count; i++)
			{
				const uint32_t ped = first + 0x700 * i;
				if ((Get<uint8_t>(flags + i) & 0x80) || ped == me)
					continue;
				const uint32_t state = Get<uint32_t>(ped + kPedState);
				if (state == 0x36 || state == 0x37 || Get<float>(ped + kPedHealth) <= 0)
					continue;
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
				default:
					return std::clamp<uint32_t>(Get<uint32_t>(info + 8), 30, 1000);
			}
		}

		/// Tommy's turn to think, the start of his own routine: a pulled trigger calls the game's gun here.
		void PlayerThinks(Regs& r)
		{
			const uint32_t ped = Get<uint32_t>(kPlayer), gp = r.get(28);
			if (g.firing)
			{
				// Back from the gun.
				g.firing = false;
				r.set(4, g.kept_a0);
				r.set(31, g.kept_ra);
				r.set(29, r.get(29) + 0x80);
				Put(gp + static_cast<uint32_t>(kGpIgnore), g.kept_ignore);
				const uint32_t type = GunType(g.kept_gun);
				if (r.get(2) & 0xFF)
				{
					g.kick = 1;
					s_host->buzz(1, type >= kShotgun && type <= kStubby ? 1.0f : type == kPython ? 0.9f : 0.6f, 0.06f);
				}
				if (s_dev_on)
					Log("shot with %u: %s, ammo %d, at %x", type, (r.get(2) & 0xFF) ? "fired" : "no", Get<int32_t>(g.kept_gun + 0xC), g.shot_at);
				return;
			}
			if (r.get(4) != ped || g.scene == Scene::Flat || !g.calibrated || !HandSeen(1))
				return;
			const uint32_t gun = GunNow(ped);
			const uint32_t type = gun ? GunType(gun) : 0;
			const bool pulled = g.in.hand[1].trigger > (g.trigger_held ? 0.35f : 0.5f);
			const bool again = g.trigger_held;
			if (!pulled || !HandGun(type) || g.scene != Scene::Foot)
			{
				g.trigger_held = pulled;
				return;
			}
			const uint32_t now = Get<uint32_t>(gp + static_cast<uint32_t>(kGpTime));
			if ((again && !Automatic(type)) || static_cast<int32_t>(now - g.next_shot) < 0 || Get<uint32_t>(gun + 4) > 1)
			{
				// Too soon, or the gun is being loaded: a pull then still counts once it can fire.
				g.trigger_held = again;
				return;
			}
			g.trigger_held = true;
			const uint32_t info = kGunInfo + kGunInfoSize * type;
			V3 wrist;
			Basis turn;
			HandNow(RoomNow(ped), 1, wrist, turn);
			const V3 muzzle = Get<V3>(info + 0x28);
			const V3 from = wrist + turn.f * std::min(muzzle.x, 0.9f) - turn.r * muzzle.y + turn.u * muzzle.z;
			const float range = std::max(Get<float>(info + 4), 30.0f);
			if (!Finite(from) || !Finite(turn.f))
				return;
			V3 at = from + turn.f * range;
			g.shot_at = FindTarget(ped, gp, from, turn.f, range, at);
			// A bullet goes on through the point.
			g.shot_from = from;
			g.shot_to = from + Unit(at - from) * range;
			g.next_shot = now + ShotPause(type, info);
			g.firing = true;
			g.kept_a0 = r.get(4);
			g.kept_ra = r.get(31);
			g.kept_gun = gun;
			g.kept_ignore = Get<uint32_t>(gp + static_cast<uint32_t>(kGpIgnore));
			const uint32_t muzzle_at = r.get(29) - 0x40;
			Put(muzzle_at, from);
			r.set(4, gun);
			r.set(5, ped);
			r.set(6, muzzle_at);
			r.set(29, r.get(29) - 0x80);
			r.set(31, r.pc);
			r.jump = kFireGun;
		}

		/// The game tests a line for a bullet: (from, to, ...). Ours goes where the hand points.
		void AimBullet(Regs& r)
		{
			if (!g.firing)
				return;
			const uint32_t type = GunType(g.kept_gun);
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
		}

		void Step()
		{
			const Scene now = SceneNow();
			const uint32_t ped = Get<uint32_t>(kPlayer);
			if (now != g.scene)
			{
				const Basis head = FromXrTurn(g.in.head_quat);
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
				(void)head;
				g.scene = now;
				g.drawn = false;
			}
			g.kick = std::max(0.0f, g.kick - kStep * 6.0f);
			{
				const uint32_t gun = Pointer(ped) ? GunNow(ped) : 0;
				s_gun_in_hand.store(gun && HandGun(GunType(gun)), std::memory_order_relaxed);
			}
			s_scene.store(static_cast<int>(now), std::memory_order_release);
			if (now == Scene::Flat)
				return;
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
			// Leaning is the head's own; walking about the room isn't Tommy's.
			const float most = 0.45f;
			const float dx = g.in.head_pos[0] - g.head_from.x, dz = g.in.head_pos[2] - g.head_from.z;
			if (const float d = std::hypot(dx, dz); d > most)
			{
				g.head_from.x += dx * (1 - most / d);
				g.head_from.z += dz * (1 - most / d);
			}
			g.head_from.y = std::max(g.head_from.y, g.in.head_pos[1] - 0.25f);

			float stick = g.in.hands_valid && g.in.hand[1].active ? g.in.hand[1].stick[0] : 0.0f;
			if (stick == 0.0f)
				stick = s_pad_turn.load(std::memory_order_relaxed);
			if (now == Scene::Foot)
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
			if (r.get(17) != kCamera || g.scene == Scene::Flat || SceneNow() != g.scene || !g.calibrated)
				return;
			const uint32_t ped = Get<uint32_t>(kPlayer);
			const Room room = RoomNow(ped);
			const Basis look = room.turn * FromXrTurn(g.in.head_quat);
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
			if (std::hypot(look.f.x, look.f.y) > 0.05f)
				Put(kCameraHeading, std::atan2(look.f.x, look.f.y));
			const float tan_h = s_set.lens > 0.1f ? s_set.lens : std::clamp(g.in.view_tan > 0.1f ? g.in.view_tan : 1.2f, 0.7f, 1.5f);
			r.setf(12, 2.0f * std::atan(tan_h) * 180.0f / kPi);
			g.pictures++;
			s_host->drew(g.in.serial, tan_h, tan_h * 0.75f);
		}

		// ---- the driver ----

		void ReadSettings()
		{
			s_set.smooth_turn = Setting("smooth_turn", 1) != 0;
			s_set.turn_speed = std::clamp(Setting("turn_speed", 130), 30.0f, 360.0f);
			s_set.snap = std::clamp(Setting("snap_degrees", 30), 10.0f, 90.0f);
			s_set.eye_height = std::clamp(Setting("eye_height", 0.68f), 0.2f, 1.2f);
			s_set.lens = Setting("lens_tan", 0);
			s_set.trails = Setting("trails", 0) != 0;
			s_set.body = Setting("body", 1) != 0;
			s_set.arms = Setting("arms", 1) != 0;
			s_set.aim_help = std::clamp(Setting("aim_help", 14), 0.0f, 45.0f);
			s_set.grip_back = std::clamp(Setting("grip_back", 0.09f), -0.2f, 0.3f);
			s_set.grip_down = std::clamp(Setting("grip_down", 0.03f), -0.2f, 0.3f);
		}

		bool Arm(const Host* host)
		{
			s_host = host;
			g = {};
			DevLoad();
			ReadSettings();
			bool ok = host->hook(0x002485DC, 0x0C04C930, kSetFov) && host->hook(0x003AEA48, Get<uint32_t>(0x003AEA48), kNearPlane) &&
			          host->hook(0x001B2D34, 0x0C098BEC, kDrawPed) && host->hook(0x001D14A0, 0x27BDFF80, kPlayerThinks);
			for (const uint32_t pc : {0x00155554u, 0x00155600u, 0x00155680u, 0x00155A58u, 0x00155C8Cu, 0x00151108u, 0x001512A0u})
				ok = ok && host->hook(pc, 0x0C0AB6A4, kBullet);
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
			if (scene == Scene::Flat)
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
				out.b[kCross] = l.trigger > 0.3f ? 1.0f : 0.0f; // run
				out.b[kSquare] = on(kA);                        // jump
				out.b[kL3] = on(kB);                            // crouch
				out.b[kL1] = on(kX);                            // the phone
				out.b[kR2] = r.stick[1] < -0.7f ? 1.0f : 0.0f;  // the next gun
				out.b[kL2] = r.stick[1] > 0.7f ? 1.0f : 0.0f;
			}
			else
			{
				out.b[kCross] = r.trigger > 0.05f ? r.trigger : 0.0f;
				out.b[kSquare] = l.trigger > 0.05f ? l.trigger : 0.0f;
				out.b[kR1] = on(kA);               // handbrake
				out.b[kL3] = on(kB);               // horn
				out.b[kL1] = on(kX);               // radio
				out.b[kR3] = r.stick_click ? 1.0f : 0.0f; // the car's own job
				out.ry = -r.stick[1];              // a bike's or a boat's trim
			}
			pad = out;
		}

		const Game s_game = {kVersion, "ViceCity", 2, Arm, Disarm, Vsync, Hit, PadNow};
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
