// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-License-Identifier: GPL-3.0

// PSXR: ported from PenguinScreen2 (PenguinVRLab/PenguinScreen2, pcsx2/VR/CameraDriver.h): the per-vsync
// camera driver that writes the head pose into a game's EE memory from its profile. PSXR's interface: the
// libretro core sets the switch and the head pose (SetEnabled, SetHead) and asks what it found (Status);
// PenguinScreen2's padLook, world projection, display fit and split screen are not part of it.

#pragma once

#include "VR/MirrorPlace.h"
#include "common/MemoryInterface.h"
#include "common/Pcsx2Types.h"

#include <string>

namespace VR::ProfileDB
{
	struct CameraDirectLook;
}

namespace VR::CameraDriver
{
	/// PSXR: the head, in the frontend's reference space (OpenXR: right-handed, +Y up, -Z forward; metres).
	struct HeadSnapshot
	{
		float orientation[4] = {0.0f, 0.0f, 0.0f, 1.0f}; ///< x, y, z, w
		float position[3] = {};
		/// PSXR: Camera Pullback, metres back along the game camera's own axis (World Scale already in it, as in
		/// `position`), for a profile whose headBasis has `pullback`.
		float pullback = 0.0f;
		/// PSXR: how much wider and taller than the game's own its picture is drawn and shown, for a profile whose
		/// camera.lens has `scaleAddress` (Azahar VR's Screen Size, Horizontal and Vertical Scale).
		float lens_scale[2] = {1.0f, 1.0f};
		/// PSXR: the widest half of the headset's view, as a tangent (0: not known), for a profile whose lens PSXR holds.
		float view_tan = 0.0f;
		bool valid = false;
		u32 serial = 0; ///< PSXR: the frontend's pose this came from (the core's own count; 0: none)
	};

	/// PSXR: a pose the game's camera took (its headBasis cave ran with it), and the lens it drew with.
	struct Take
	{
		u32 id = 0;           ///< counts takes, from 1
		u32 serial = 0;       ///< HeadSnapshot::serial of the head the camera took
		float fov_tan_v = 0;  ///< tan of half the vertical field of view (0: the profile has no lens)
		float fov_tan_h = 0;  ///< the same, horizontal
		float units_per_metre = 0; ///< the game's world scale (0: not measured)
		float depth_near = 0; ///< metres at the depth buffer's nearest value (0: not measured)
		/// directLook: the game's camera took this turn of the head about the vertical and up or down (radians, left is
		/// more, after the profile's limits) and never its tilt. The picture is level, whatever the head was.
		bool turned = false;
		float yaw_rad = 0;
		float pitch_rad = 0; ///< up positive; 0 where the profile carries yaw alone
	};

	/// PSXR: what the driver knows about the running game, for the core's read-back and log.
	struct Status
	{
		std::string serial;
		bool has_profile = false; ///< a profile with a camera block matched the disc
		bool drivable = false;    ///< ... and this port can drive it (immersive_ok)
		bool armed = false;       ///< switched on, pose valid, guards pass: writing this vsync
		bool tracking = false;    ///< armed, and the game's camera took the head lately (PSXR: headBasis counter)
		bool has_pullback = false; ///< the profile's caves can move the camera back (headBasis pullback, and a scale)
		bool has_scale = false;   ///< the profile has a lens and the world's scale: each eye its own picture
		bool has_window = false;  ///< the profile's caves can draw a wider and taller picture (camera.lens scaleAddress)
		unsigned writes = 0;      ///< camera ops written at the last armed vsync
		/// The head goes in through a directLook hook. Then there is a take for every armed vsync (serial 0: the camera
		/// took no head), and a frame shows the take `look_frame_age` before its vsync's.
		bool look = false;
		u32 look_frame_age = 0;
	};

	/// Any thread. Off: every op the driver wrote is handed back to the game at the next vsync.
	void SetEnabled(bool on);
	/// Any thread: the head pose for the next vsync.
	void SetHead(const HeadSnapshot& head);
	/// Any thread.
	Status GetStatus();

	/// The EE thread, every vsync (VMManager::Internal::VSyncOnCPUThread).
	void Apply();

	/// PSXR, the EE thread at a vsync (after Apply, as the vsync goes to the GS): the latest take's id (0: none).
	u32 FrameTag();
	/// PSXR, any thread: the latest take. False: none yet.
	bool LatestTake(Take* out);
	/// PSXR, the GS thread: the tag of the vsync it is presenting (MTGS hands it over with the vsync).
	void SetGsTag(u32 tag);
	u32 GsTag();
	/// PSXR, any thread: the take `back` takes before the one tagged `tag`. False: not kept any more, or none.
	bool TakeBefore(u32 tag, u32 back, Take* out);
	/// PSXR, the GS thread: where the rear view mirror hangs in the car, and the turn of the head the picture being drawn
	/// has. False: the game's camera is its own now, or the profile has no mirror.
	bool MirrorNow(MirrorShape* shape, Take* turn);

	/// A save state was loaded: everything the driver remembered about guest memory is stale.
	void OnStateLoaded();

	/// PSXR, the EE thread, around a save state: the state holds the game's own lens, not the one held for the headset.
	void BeforeStateSave();
	void AfterStateSave();

	/// PSXR, any thread: the game is being unloaded. What directLook remembers about its memory goes at the next vsync.
	void OnGameUnloaded();

	/// PSXR: the head's turn a directLook hook applies: limited, and 0 for an axis the lever doesn't carry.
	struct LookAngles
	{
		float yaw_rad = 0.0f;
		float pitch_rad = 0.0f;
	};
	/// The profile's `hudShow`: its word in the game's code while the look camera is on, the game's own otherwise.
	/// Only ever one of the two over the other. True: written.
	bool ShowHud(const ProfileDB::CameraDirectLook& dl, bool on, MemoryInterface& mem);
	LookAngles PlanLook(const ProfileDB::CameraDirectLook& dl, float head_yaw_rad, float head_pitch_rad);

	void HeadEulerYXZ(const float q[4], float out[3]);
}
