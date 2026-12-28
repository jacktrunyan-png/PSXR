// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// PSXR: depth pictures a game reads back from GS memory each frame (GameIndex keepDepthReads, with
// hwDownloadMode NoReadbacks). NoReadbacks never brings a drawn picture into GS memory, so such a read
// gives the same bytes each time, yet the EE thread waited for the GS thread to finish everything
// before it: the two took turns. The first whole read is kept and given again. EE thread only.

#pragma once

#include "common/Pcsx2Types.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

class KeptReads
{
public:
	/// PSMZ32, PSMZ24, PSMZ16 and PSMZ16S: BITBLTBUF's SPSM.
	static constexpr bool IsDepth(u64 bitbltbuf)
	{
		const u32 psm = static_cast<u32>(bitbltbuf >> 24) & 0x3F;
		return psm == 0x30 || psm == 0x31 || psm == 0x32 || psm == 0x3A;
	}

	/// The half of BITBLTBUF and TRXPOS that says where a read comes from; the other half is a write's.
	static constexpr u64 Source(u64 reg) { return reg & 0xFFFFFFFFull; }

	/// The bytes of the transfer the registers describe; 0 for one that can't be kept.
	static constexpr u32 Size(u64 bitbltbuf, u64 trxreg)
	{
		const u32 w = static_cast<u32>(trxreg) & 0xFFF, h = static_cast<u32>(trxreg >> 32) & 0xFFF;
		const u32 psm = static_cast<u32>(bitbltbuf >> 24) & 0x3F;
		const u32 bits = (psm == 0x30) ? 32 : (psm == 0x31) ? 24 : 16;
		const u32 size = w * h * bits / 8;
		return (size % 16 == 0) ? size : 0;
	}

	/// Fills `mem` from a kept read, or returns false: read it from the GS, then call Read().
	bool Give(void* mem, u32 bytes, u64 blit, u64 pos, u64 reg)
	{
		blit = Source(blit);
		pos = Source(pos);
		Entry* e = Find(blit, pos, reg);
		if (!e || !e->whole || bytes == 0 || e->at + bytes > e->data.size())
		{
			if (e && e->whole)
				*e = {}; // not read the way it was: from the GS again
			return false;
		}
		std::memcpy(mem, e->data.data() + e->at, bytes);
		e->at = (e->at + bytes == e->data.size()) ? 0 : e->at + bytes;
		return true;
	}

	/// What the GS gave for a read Give() refused.
	void Read(const void* mem, u32 bytes, u64 blit, u64 pos, u64 reg)
	{
		const u32 size = Size(blit, reg);
		if (size == 0 || bytes == 0)
			return;
		blit = Source(blit);
		pos = Source(pos);
		Entry* e = Find(blit, pos, reg);
		if (!e)
		{
			e = &m_entries[m_next];
			m_next = (m_next + 1) % m_entries.size();
			*e = {blit, pos, reg, {}, 0, false, true};
		}
		if (e->data.size() + bytes > size)
		{
			*e = {};
			return;
		}
		const u8* from = static_cast<const u8*>(mem);
		e->data.insert(e->data.end(), from, from + bytes);
		e->whole = (e->data.size() == size);
	}

	void Clear()
	{
		for (Entry& e : m_entries)
			e = {};
	}

private:
	struct Entry
	{
		u64 blit = 0, pos = 0, reg = 0;
		std::vector<u8> data;
		size_t at = 0; ///< where a read given in pieces goes on
		bool whole = false;
		bool used = false;
	};

	Entry* Find(u64 blit, u64 pos, u64 reg)
	{
		const auto it = std::find_if(m_entries.begin(), m_entries.end(),
			[&](const Entry& e) { return e.used && e.blit == blit && e.pos == pos && e.reg == reg; });
		return it == m_entries.end() ? nullptr : &*it;
	}

	std::array<Entry, 4> m_entries;
	size_t m_next = 0;
};
