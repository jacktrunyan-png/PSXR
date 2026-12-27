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

		enum Hook
		{
			kSetFov,
			kNearPlane,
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
		};
		State g;

		struct Settings
		{
			bool smooth_turn = true;
			float turn_speed = 130; // degrees a second
			float snap = 30;
			float eye_height = 0.68f;
			float lens = 0; // tangent of half the width; 0: the headset's
		};
		Settings s_set;

		// What the libretro thread needs.
		std::atomic<int> s_scene{0};
		std::atomic<float> s_pad_turn{0};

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
		}

		bool Arm(const Host* host)
		{
			s_host = host;
			g = {};
			DevLoad();
			ReadSettings();
			const bool ok = host->hook(0x002485DC, 0x0C04C930, kSetFov) && host->hook(0x003AEA48, Get<uint32_t>(0x003AEA48), kNearPlane);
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
				out.b[kCircle] = r.trigger > 0.4f ? 1.0f : 0.0f;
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
