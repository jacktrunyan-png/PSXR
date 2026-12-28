// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0+

// PSXR: the depth pictures NoReadbacks gives again without waiting (GameIndex keepDepthReads, KeptReads.h).

#include "pcsx2/KeptReads.h"

#include <gtest/gtest.h>

namespace
{
	// NASCAR Thunder 2004's: 320 x 448 of PSMZ16S at 0x2300, ten pages wide.
	constexpr u64 kBlit = 0x2300ull | (10ull << 16) | (0x3Aull << 24);
	constexpr u64 kSize = 320ull | (448ull << 32);
	constexpr u32 kBytes = 320 * 448 * 2;
} // namespace

TEST(KeptReads, OnlyDepth)
{
	EXPECT_TRUE(KeptReads::IsDepth(kBlit));
	EXPECT_FALSE(KeptReads::IsDepth(0x2300ull | (10ull << 16))); // PSMCT32
	EXPECT_FALSE(KeptReads::IsDepth(0x13ull << 24)); // PSMT8
	EXPECT_EQ(KeptReads::Size(kBlit, kSize), kBytes);
}

TEST(KeptReads, SecondReadIsTheFirst)
{
	KeptReads k;
	std::vector<u8> first(kBytes), out(kBytes);
	for (u32 i = 0; i < kBytes; i++)
		first[i] = static_cast<u8>(i * 7);
	EXPECT_FALSE(k.Give(out.data(), kBytes, kBlit, 0, kSize));
	k.Read(first.data(), kBytes, kBlit, 0, kSize);
	ASSERT_TRUE(k.Give(out.data(), kBytes, kBlit, 0, kSize));
	EXPECT_EQ(out, first);
	// What a write's half of the registers holds is no part of it; the other half of the picture is another read.
	EXPECT_TRUE(k.Give(out.data(), kBytes, kBlit | (0x1234ull << 32), 5ull << 32, kSize));
	EXPECT_FALSE(k.Give(out.data(), kBytes, kBlit, 320, kSize));
	k.Clear();
	EXPECT_FALSE(k.Give(out.data(), kBytes, kBlit, 0, kSize));
}

TEST(KeptReads, InPieces)
{
	KeptReads k;
	std::vector<u8> first(kBytes), out(kBytes);
	for (u32 i = 0; i < kBytes; i++)
		first[i] = static_cast<u8>(i * 13);
	constexpr u32 kHalf = kBytes / 2;
	for (u32 at = 0; at < kBytes; at += kHalf)
	{
		EXPECT_FALSE(k.Give(out.data(), kHalf, kBlit, 0, kSize)); // not kept till it is whole
		k.Read(first.data() + at, kHalf, kBlit, 0, kSize);
	}
	for (int n = 0; n < 2; n++)
	{
		std::fill(out.begin(), out.end(), 0);
		for (u32 at = 0; at < kBytes; at += kHalf)
			ASSERT_TRUE(k.Give(out.data() + at, kHalf, kBlit, 0, kSize));
		EXPECT_EQ(out, first);
	}
	// More than is left of it: from the GS again, and kept anew.
	EXPECT_TRUE(k.Give(out.data(), kHalf, kBlit, 0, kSize));
	EXPECT_FALSE(k.Give(out.data(), kBytes, kBlit, 0, kSize));
	k.Read(first.data(), kBytes, kBlit, 0, kSize);
	EXPECT_TRUE(k.Give(out.data(), kBytes, kBlit, 0, kSize));
}
