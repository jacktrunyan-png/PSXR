// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-License-Identifier: GPL-3.0

// PSXR: ported from PenguinScreen2 (PenguinVRLab/PenguinScreen2, pcsx2/VR/VRProfileDB.h), cut down to the
// camera block of a profile (head pose into the game's EE memory) and the lookup by serial and CRC. The
// screen, stereo, projection, controls and hands blocks are not part of PSXR's port: their keys are read past.
// The fov block is read only for a game with a directLook aim. PSXR's own additions are marked "PSXR:".

#pragma once

#include "VR/HudTrim.h"
#include "VR/MirrorPlace.h"
#include "VR/StickCurve.h"
#include "common/Pcsx2Types.h"

#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace VR::ProfileDB
{
	enum class CameraEncoding
	{
		F32,
		S16_12,
		S32Angle,
	};

	enum class CameraSource
	{
		Constant,
		HeadYaw,
		HeadPitch,
		HeadRoll,
		HeadX,
		HeadY,
		HeadZ,
	};

	enum class CameraCompose
	{
		Absolute,
		Delta,
		Anchored,
	};

	enum class CameraWrap
	{
		None,
		Deg360,
	};

	struct CameraGuard
	{
		u32 ee_address = 0;
		u32 equals = 0;
		u8 width = 4;
		bool not_equals = false;
		bool is_chain = false;
		u32 pointer_addr = 0;
		std::vector<s32> deref_offsets;
		s32 offset = 0;

		bool operator==(const CameraGuard&) const = default;
	};

	struct CameraWriteOp
	{
		u32 ee_address = 0;
		bool relative = false;
		CameraEncoding encoding = CameraEncoding::F32;
		CameraSource source = CameraSource::Constant;
		CameraCompose compose = CameraCompose::Absolute;
		CameraWrap wrap = CameraWrap::None;
		float scale = 1.0f;
		float bias = 0.0f;
		float clamp_min = -std::numeric_limits<float>::infinity();
		float clamp_max = std::numeric_limits<float>::infinity();
		float axis_sign = 1.0f;
		bool anchor_head = true;
		std::vector<CameraGuard> when;
	};

	enum class MatrixComposeOrder
	{
		Pre,
		Post,
	};

	struct CameraMatrixOp
	{
		u32 ee_address = 0;
		bool relative = false;
		bool anchored = false;
		MatrixComposeOrder order = MatrixComposeOrder::Pre;
		bool also_transpose = false;
		u32 transpose_address = 0;
		float axis_sign_yaw = 1.0f;
		float axis_sign_pitch = 1.0f;
		float axis_sign_roll = 1.0f;
		float yaw_min_deg = -std::numeric_limits<float>::infinity();
		float yaw_max_deg = std::numeric_limits<float>::infinity();
		float pitch_min_deg = -std::numeric_limits<float>::infinity();
		float pitch_max_deg = std::numeric_limits<float>::infinity();
		float roll_min_deg = -std::numeric_limits<float>::infinity();
		float roll_max_deg = std::numeric_limits<float>::infinity();
		std::vector<CameraGuard> when;
	};

	// PSXR: the head's rotation as a 3x3 basis for a code cave in the game (see `silence`) to multiply into the
	// game's camera. Written at `address` every armed vsync as three rows of four floats (x, y, z, 0), row j =
	// the j-th head axis (right, up, back) in the reference space's coordinates, i.e. the transpose of the head's
	// rotation matrix. Identity whenever the driver is not armed, so a cave still reached sees no turn. The
	// cave owns how the game's axes map onto these (`axisSign*` flips an axis before the write).
	//
	// `counter`: a word the cave adds one to each time it runs. Then the driver calls a frame tracked only while
	// it keeps moving (the game is drawing its 3D camera), not on screens where the camera code does not run.
	struct CameraHeadBasisOp
	{
		u32 address = 0;
		u32 counter_address = 0; ///< 0: none (tracked whenever armed)
		/// `pullback`: a float the driver writes with the basis: how far back along the game's own axis the camera sits
		/// (game units, so the profile needs camera.lens unitsPerMetre). `pullbackKept`: 64 bytes the cave keeps moves
		/// in, cleared on a disarm. 0: the profile has no Camera Pullback.
		u32 pullback_address = 0;
		u32 pullback_kept_address = 0;
		static constexpr u32 kPullbackKeptBytes = 64;
		float axis_sign_yaw = 1.0f;
		float axis_sign_pitch = 1.0f;
		float axis_sign_roll = 1.0f;
		std::vector<CameraGuard> when;
	};

	// PSXR: the lens the game draws its 3D with, so the frontend shows a tracked frame at that field of view
	// (sent with RETRO_ENVIRONMENT_PSXR_SET_VIEW_POSES). `fovAddress`: a float, the full vertical field of view
	// in degrees (or `fov`, a fixed one). `aspectAddress`: a float, the projection's height over its width (or
	// `aspect`, a fixed one; 0.75 for a plain 4:3 game, 0.5625 for 16:9 drawn into the 4:3 picture). Read when the
	// camera takes the head (the headBasis counter moves). The picture is taken to fill the frame.
	struct CameraLens
	{
		u32 fov_address = 0; ///< 0: `fov_deg`
		float fov_deg = 0.0f;
		u32 aspect_address = 0; ///< 0: `aspect`
		float aspect = 0.75f;
		/// `unitsPerMetre`: the game's world units in a metre (a person's height in the game against 1.7 m), so each eye
		/// is drawn from its real place. 0: not measured, both eyes get the same picture.
		float units_per_metre = 0.0f;
		/// `depthNear`: metres from the camera at the nearest value of the game's depth buffer, whose depth is even in
		/// 1 / distance (0: not measured). The host then makes the eyes' pictures of one from its depth.
		float depth_near = 0.0f;
		/// `scaleAddress`: two floats a cave multiplies the projection's scales with (across, up and down): one over how
		/// much wider and taller than its own the game draws its picture (0: its own). 0: the profile has no such cave.
		u32 scale_address = 0;
		/// `model: invtan` with `readback`, `tanX` and `tanY` instead of a field of view: a float the game keeps its
		/// projection's scale in, and half the picture's width and height as tangents when it is 1; both are divided by
		/// it (PenguinScreen2's projection.frustum). 0: the lens is `fov`.
		u32 invtan_address = 0;
		float tan_x = 0.0f;
		float tan_y = 0.0f;
	};

	// directLook's `aim` (PenguinScreen2's CameraDirectLever, kind Aim): a hook on the instruction at `hook`, where the
	// game holds `expect` and a register points at the camera's look direction (or two at its eye and target). PSXR: the
	// `yaw` and `pitch` levers, callers and fitted angles are not ported.
	struct CameraDirectLook
	{
		u32 hook_address = 0;
		u32 expect = 0;
		u8 reg = 0;     ///< the direction's, or the target's
		u8 eye_reg = 0; ///< 0: `reg` holds a direction
		bool carry_yaw = true;
		bool carry_pitch = true;
		float yaw_sign = 1.0f;
		float pitch_sign = 1.0f;
		float max_yaw_deg = 80.0f;
		float max_pitch_deg = 30.0f;
		std::vector<CameraGuard> when;
		/// PSXR: `frameAge`: vsyncs from the one after a turn to the one that shows the picture drawn with it.
		u32 frame_age = 2;
		static constexpr u32 kMaxFrameAge = 12;
		/// PSXR: `hudStay: [left, top, right, bottom]`, percent of the view: what HUD Spacing leaves where the game
		/// draws it. A byte each, left lowest; 0: nothing.
		u32 hud_stay = 0;
		/// PSXR: `hudMarkers: [least, most]`: the size, in the game's pixels, of the square badges it puts over things in
		/// its world, which HUD Spacing leaves there. Least in the low byte, most in the next; 0: none.
		u32 hud_markers = 0;
		/// PSXR: `hudShow: { address, expect, value }`: one word of the game's code that keeps a part of its HUD out of
		/// the look camera's picture, and what lets it in. Only while that camera is on. Address 0: none.
		u32 show_address = 0;
		u32 show_expect = 0;
		u32 show_value = 0;
	};

	// PSXR: the one lever and scene of a `fov` block that PSXR drives (LensLever.h).
	struct LensLever
	{
		u32 address = 0;
		std::vector<std::pair<float, float>> pairs; ///< the lever's value, the field of view across in degrees
		bool angle = false;                         ///< `model: angle`: the value is the field of view up and down, degrees
		float k = 0.0f; ///< from the pairs (FitLens): value times tan(half of it); `angle`: tan(across) over tan(up)
		std::vector<CameraGuard> when;
	};

	struct CameraBase
	{
		std::vector<u8> pattern;
		std::vector<u8> mask;
		u32 scan_start = 0x00100000;
		u32 scan_end = 0x02000000;
		bool is_pointer = false;
		u32 pointer_addr = 0;
		std::vector<s32> deref_offsets;
		s64 base_offset = 0;
		bool has_validate = false;
		s64 validate_offset = 0;
		u32 validate_equals = 0;
	};

	struct CameraSilence
	{
		u32 ee_address = 0;
		u32 value_on = 0;
		u32 value_off = 0;
	};

	/// PSXR: `vu1: - { micro, words, match: [{ micro, words }] }`: code for VU1's program memory, written once every
	/// `match` is there (VR/Vu1Patch.h). Byte addresses; `words` in pairs, lower then upper.
	struct CameraVu1Patch
	{
		struct Code
		{
			u32 micro = 0;
			std::vector<u32> words;
		};
		Code code;
		std::vector<Code> match;
	};

	/// PSXR: `follow: { when, counter, frameAge }`, for a game whose matrixWrites turn only some of its cameras. While
	/// `when` holds and `counter` (a word the profile's cave adds one to each time it turns the camera) moves, frames
	/// are shown where the head was; otherwise on the screen. `frameAge`: vsyncs from a turn to its frame.
	struct CameraFollow
	{
		std::vector<CameraGuard> when;
		u32 counter_address = 0;
		u32 frame_age = 2;
		/// `hudAll: true`: HUD Spacing moves everything drawn over the world while the head turns the camera, and nothing
		/// while it doesn't.
		bool hud_all = false;
		/// `mirror: { screen, centre, size, turn, takesBack }`: the sprite that pastes the rear view mirror at `screen` (where
		/// its picture is in memory goes by the track) and the flat frame round it are put in the car (MirrorPlace.h). `takesBack`: vsyncs from the turn its picture was drawn with to the GS drawing it.
		bool has_mirror = false;
		MirrorShape mirror;
		u32 mirror_takes_back = 0;
		/// `hudTrim: [{ box, z, move?, early? }]`: pieces of the HUD that are left out, or moved, while the head turns the camera
		/// (HudTrim.h).
		std::vector<HudTrim> hud_trims;
		/// `steer: { dead, power, feel }`: the game's own curve of the left stick, and the one wanted (StickCurve.h).
		std::optional<StickCurve> steer;
	};

	struct CameraCodeHook
	{
		bool enabled = false;
		u32 hook_address = 0;
		u32 cave_address = 0;
		u32 scratch_address = 0;
		u32 tail_jump_address = 0;
		CameraSource source = CameraSource::HeadYaw;
		float scale = 1.0f;
		float axis_sign = 1.0f;
		u8 target_fpr = 13;
		u8 scratch_fpr = 1;
		u8 addr_gpr = 1;
	};

	struct CameraProfile
	{
		std::vector<CameraWriteOp> writes;
		std::vector<CameraMatrixOp> matrix_writes;
		std::vector<CameraHeadBasisOp> head_basis; // PSXR
		std::optional<CameraLens> lens;            // PSXR
		std::optional<CameraBase> base;
		std::vector<CameraGuard> guards;
		std::vector<CameraSilence> silence;
		std::vector<CameraVu1Patch> vu1;    // PSXR
		std::optional<CameraFollow> follow; // PSXR
		std::string driver;                 // PSXR: `driver: name`, a game's own code (GameDriver.h) in place of everything above
		std::vector<CameraCodeHook> code_hooks;
		bool requires_world_projection = false;
		std::optional<CameraDirectLook> direct_look;
		std::optional<LensLever> lens_lever; // PSXR: from the profile's fov block, with direct_look or follow
		// PSXR: blocks of PenguinScreen2's camera that this port does not drive (padLook, a directLook it can't).
		std::vector<std::string> not_ported;

		/// PSXR: the head moves this game's camera through this port (the core's immersive_ok read-back). Constant
		/// writes alone (Richard Burns Rally's hidden cameras) are not a head-driven camera.
		bool Drivable() const
		{
			if (requires_world_projection)
				return false;
			if (!matrix_writes.empty() || !head_basis.empty() || direct_look.has_value() || !driver.empty())
				return true;
			for (const CameraCodeHook& h : code_hooks)
			{
				if (h.enabled && h.source != CameraSource::Constant)
					return true;
			}
			for (const CameraWriteOp& w : writes)
			{
				if (w.source != CameraSource::Constant)
					return true;
			}
			return false;
		}
	};

	struct Profile
	{
		std::string serial;
		std::string name;
		std::vector<u32> crcs;
		std::optional<CameraProfile> camera;
		std::string source_path;
	};

	/// Loads every profile file once (shipped folder, then the user folder, which overrides per serial).
	void EnsureLoaded();

	/// Forget the loaded profiles (the next EnsureLoaded reads the folders again).
	void Reset();

	/// The profile for this disc, or null. A profile with `crcs` only matches those CRCs.
	const Profile* Lookup(std::string_view serial, u32 crc);
}
