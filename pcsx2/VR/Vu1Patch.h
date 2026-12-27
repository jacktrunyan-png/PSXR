// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0

// PSXR: a profile's `vu1` list: code written into VU1's program memory beside a game's own programs. After
// PenguinScreen2's Vu1Tracker (pcsx2/VR/VRMods.h): a copy of what the game has uploaded says when the programs a
// patch belongs to are all there, and only then is it written.

#pragma once

#include "VR/VRProfileDB.h"

#include "common/Pcsx2Types.h"

#include <array>
#include <vector>

namespace VR::Vu1Patch
{
	inline constexpr u32 kMicroBytes = 0x4000;

	class Tracker
	{
	public:
		/// `micro`: VU1's program memory as it is now, kMicroBytes of it.
		void Start(const std::vector<ProfileDB::CameraVu1Patch>* patches, const u8* micro);
		void Stop() { m_patches = nullptr; }
		bool Active() const { return m_patches != nullptr; }
		const std::vector<ProfileDB::CameraVu1Patch>* Patches() const { return m_patches; }

		/// The game's upload; it wraps at the end of the memory.
		void Store(u32 address, const void* data, u32 bytes);
		/// The patches whose programs are all there and which aren't themselves.
		std::vector<const ProfileDB::CameraVu1Patch*> Due() const;
		/// `patch` was written.
		void Commit(const ProfileDB::CameraVu1Patch& patch);

	private:
		const std::vector<ProfileDB::CameraVu1Patch>* m_patches = nullptr;
		std::array<u8, kMicroBytes> m_shadow{};
	};

	/// The EE thread, each vsync: the patches to keep in (null or empty: none).
	void Keep(const std::vector<ProfileDB::CameraVu1Patch>* patches);
	/// The EE thread: a state was loaded, or no game runs. Keep() looks at the program memory again.
	void Forget();
	/// The EE thread, after a VIF1 MPG was written or queued.
	void OnUpload(u32 address, const void* data, u32 bytes);
} // namespace VR::Vu1Patch
