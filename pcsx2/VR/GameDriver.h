// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0

// PSXR: a game that needs more than its camera turned: code of its own, run beside the game. The host (GameDriver.cpp)
// gives it the headset and the controllers each vsync, calls it when the game reaches the places it asked for, and
// lets it change the buttons before the game reads them. This header is all a driver sees of the emulator, so one can
// also be built alone and loaded while it is worked on (PSXR_GAME_DRIVER=/path/driver.so, development only).

#pragma once

#include <cstdint>

namespace VR::GameDriver
{
	inline constexpr uint32_t kVersion = 1;

	/// Positions are metres in the frontend's space (OpenXR: +X right, +Y up, -Z forward); turns are x, y, z, w.
	struct Hand
	{
		bool active = false; ///< the controller is seen
		float pos[3] = {};
		float quat[4] = {0, 0, 0, 1}; ///< it points along its -Z
		float trigger = 0, grip = 0;  ///< 0..1
		float stick[2] = {};          ///< right and up positive
		bool stick_click = false;
	};

	enum Button : uint32_t
	{
		kA = 1u << 0,
		kB = 1u << 1,
		kX = 1u << 2,
		kY = 1u << 3,
		kMenu = 1u << 4,
	};

	struct Input
	{
		uint32_t serial = 0; ///< the head's, handed back with Host::drew
		bool head_valid = false;
		float head_pos[3] = {};
		float head_quat[4] = {0, 0, 0, 1};
		float view_tan = 0; ///< the widest half of the headset's view, as a tangent (0: not known)
		bool hands_valid = false; ///< the controllers belong to the game now (no menu of the app is open)
		Hand hand[2];             ///< left, right
		uint32_t buttons = 0;
	};

	enum PadButton
	{
		kUp,
		kRight,
		kDown,
		kLeft,
		kTriangle,
		kCircle,
		kCross,
		kSquare,
		kSelect,
		kStart,
		kL1,
		kL2,
		kR1,
		kR2,
		kL3,
		kR3,
		kPadButtons
	};

	/// The game's controller: buttons 0..1, sticks -1..1 with right and down positive.
	struct Pad
	{
		float b[kPadButtons] = {};
		float lx = 0, ly = 0, rx = 0, ry = 0;
	};

	/// The game's registers at a hook, before the instruction there runs. A driver may change them. `jump`: go on at this
	/// address instead (0: go on here).
	struct Regs
	{
		uint64_t* gpr = nullptr; ///< two each
		void* fpr = nullptr;     ///< the emulator's own form: getf and setf
		float (*read_f)(const void* fpr, int n) = nullptr;
		void (*write_f)(void* fpr, int n, float v) = nullptr;
		uint32_t pc = 0;
		uint32_t jump = 0;

		uint32_t get(int n) const { return static_cast<uint32_t>(gpr[2 * n]); }
		float getf(int n) const { return read_f(fpr, n); }
		void setf(int n, float v) { write_f(fpr, n, v); }
		void set(int n, uint32_t v) { gpr[2 * n] = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v))); }
	};

	enum class Hud
	{
		Usual,
		All, ///< everything drawn over the world stands at the HUD's place (HUD Spacing)
	};

	struct Host
	{
		uint32_t version = kVersion;
		uint8_t* ram = nullptr; ///< the game's memory. Data only: code goes through `code`.
		uint32_t ram_size = 0;

		/// Calls Game::hit(id) each time the game reaches `pc`, which must hold `expect` and be no delay slot.
		bool (*hook)(uint32_t pc, uint32_t expect, int id) = nullptr;
		/// Changes an instruction from `expect` to `word`; put back when the driver is taken out.
		bool (*code)(uint32_t address, uint32_t expect, uint32_t word) = nullptr;
		void (*log)(const char* text) = nullptr;
		/// A setting of the game's (the ini's section Game::name).
		double (*setting)(const char* key, double fallback) = nullptr;
		/// The game's camera has just been given the head `serial`, at this lens (tangents of half the view).
		void (*drew)(uint32_t serial, float tan_h, float tan_v) = nullptr;
		void (*hud)(Hud rule) = nullptr;
		/// Shakes a controller: 0..1 for so many seconds.
		void (*buzz)(int hand, float strength, float seconds) = nullptr;
	};

	struct Game
	{
		uint32_t version = kVersion;
		const char* name = nullptr;
		/// Vsyncs from the one after the camera took the head to the one that shows its picture.
		uint32_t frame_age = 2;
		/// The game is there and Immersive is on: hooks and code. Again after a state is loaded. False: not this game.
		bool (*arm)(const Host* host) = nullptr;
		/// The hooks are out and the code is the game's again.
		void (*disarm)() = nullptr;
		/// The EE thread, every vsync while armed, and at the hooks.
		void (*vsync)(const Input& in) = nullptr;
		void (*hit)(int id, Regs& r) = nullptr;
		/// Another thread, before the game's next read of its controller.
		void (*pad)(Pad& pad, const Input& in) = nullptr;
	};

	using Entry = const Game* (*)();
	/// The name a driver built alone gives its Entry.
	inline constexpr const char* kEntryName = "PsxrGameDriver";
}

namespace VR::GameDriver::Games
{
	const Game* ViceCity();
}
