// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0

#include "VR/Vu1Patch.h"

#include "Common.h"
#include "MTVU.h"
#include "VUmicro.h"

#include "common/Console.h"

#include <algorithm>
#include <cstring>

namespace VR::Vu1Patch
{
	void Tracker::Start(const std::vector<ProfileDB::CameraVu1Patch>* patches, const u8* micro)
	{
		m_patches = patches;
		std::memcpy(m_shadow.data(), micro, kMicroBytes);
	}

	void Tracker::Store(u32 address, const void* data, u32 bytes)
	{
		const u8* from = static_cast<const u8*>(data);
		address &= kMicroBytes - 1;
		while (bytes > 0)
		{
			const u32 n = std::min(bytes, kMicroBytes - address);
			std::memcpy(m_shadow.data() + address, from, n);
			from += n;
			bytes -= n;
			address = 0;
		}
	}

	std::vector<const ProfileDB::CameraVu1Patch*> Tracker::Due() const
	{
		std::vector<const ProfileDB::CameraVu1Patch*> due;
		if (!m_patches)
			return due;
		const auto there = [this](u32 at, const std::vector<u32>& words) {
			return std::memcmp(m_shadow.data() + at, words.data(), words.size() * 4) == 0;
		};
		for (const ProfileDB::CameraVu1Patch& p : *m_patches)
		{
			if (!there(p.code.micro, p.code.words) &&
				std::all_of(p.match.begin(), p.match.end(), [&](const auto& m) { return there(m.micro, m.words); }))
				due.push_back(&p);
		}
		return due;
	}

	void Tracker::Commit(const ProfileDB::CameraVu1Patch& patch)
	{
		Store(patch.code.micro, patch.code.words.data(), static_cast<u32>(patch.code.words.size()) * 4);
	}

	namespace
	{
		Tracker s_tracker;
		std::vector<const ProfileDB::CameraVu1Patch*> s_said;

		void WriteDue()
		{
			for (const ProfileDB::CameraVu1Patch* p : s_tracker.Due())
			{
				const u32 bytes = static_cast<u32>(p->code.words.size()) * 4;
				if (THREAD_VU1)
					vu1Thread.WriteMicroMem(p->code.micro, p->code.words.data(), bytes);
				else
				{
					CpuVU1->Clear(p->code.micro, bytes);
					std::memcpy(VU1.Micro + p->code.micro, p->code.words.data(), bytes);
				}
				s_tracker.Commit(*p);
				if (std::find(s_said.begin(), s_said.end(), p) == s_said.end())
				{
					s_said.push_back(p);
					Console.WriteLnFmt("(VR) vu1 patch written: {} instructions at {:#06x}, beside the game's own programs.",
						p->code.words.size() / 2, p->code.micro);
				}
			}
		}
	} // namespace

	void Keep(const std::vector<ProfileDB::CameraVu1Patch>* patches)
	{
		if (patches && patches->empty())
			patches = nullptr;
		if (patches == s_tracker.Patches())
			return;
		s_said.clear();
		if (!patches)
		{
			s_tracker.Stop(); // the code stays, unused: nothing of the game's points at it any more
			return;
		}
		if (THREAD_VU1)
			vu1Thread.WaitVU();
		s_tracker.Start(patches, VU1.Micro);
		WriteDue();
	}

	void Forget()
	{
		s_tracker.Stop();
	}

	void OnUpload(u32 address, const void* data, u32 bytes)
	{
		if (!s_tracker.Active() || bytes == 0)
			return;
		s_tracker.Store(address, data, bytes);
		WriteDue();
	}
} // namespace VR::Vu1Patch
