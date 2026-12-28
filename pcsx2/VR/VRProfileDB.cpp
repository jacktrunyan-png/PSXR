// SPDX-FileCopyrightText: 2026 Patrick Carey <patrickfcarey@gmail.com>
// SPDX-License-Identifier: GPL-3.0

// PSXR: ported from PenguinScreen2 (PenguinVRLab/PenguinScreen2, pcsx2/VR/VRProfileDB.cpp): the camera block's
// parser (writes, matrixWrites, base, guards, silence, codeHooks, requiresWorldProjection) as he wrote it, with
// the stereo/screen/projection/controls/hands parsers, variant lists, the launch-time validation dialog and
// the user-folder seeding left out. File loading and lookup are PSXR's own, smaller: shipped folder
// <resources>/vr-profiles, then <data>/vr-profiles (a user file overrides the shipped one for its serial), then
// $PSXR_VR_PROFILES_DIR for development. PSXR additions are marked "PSXR:".

#include "VR/VRProfileDB.h"
#include "VR/ExecHook.h"
#include "VR/LensLever.h"

#include "Config.h"

#include "common/Console.h"
#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/StringUtil.h"
#include "common/YAML.h"

#include "fmt/format.h"

#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>

namespace
{
	std::mutex s_mutex;
	bool s_loaded = false;
	std::map<std::string, VR::ProfileDB::Profile> s_profiles; // lower-case serial -> profile

	std::string_view nodeVal(const ryml::ConstNodeRef& node)
	{
		return node.has_val() ? std::string_view(node.val().data(), node.val().size()) : std::string_view();
	}

	std::optional<float> parseWholeFloat(std::string_view text, const std::string_view key)
	{
		const auto is_ws = [](const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
		while (!text.empty() && is_ws(text.front()))
			text.remove_prefix(1);
		while (!text.empty() && is_ws(text.back()))
			text.remove_suffix(1);
		std::string_view rest;
		const std::optional<float> v = StringUtil::FromChars<float>(text, &rest);
		if (!v.has_value())
			return std::nullopt;
		if (!rest.empty())
		{
			Console.WarningFmt("(VR) ProfileDB: refused {} = '{}' (not a number)", key, text);
			return std::nullopt;
		}
		if (!std::isfinite(v.value()))
		{
			Console.WarningFmt("(VR) ProfileDB: refused {} = '{}' (not finite)", key, text);
			return std::nullopt;
		}
		return v;
	}

	void readOptionalFloat(const std::string_view serial, const ryml::ConstNodeRef& node,
		const char* key, const char* what, float& dst)
	{
		if (!node.has_child(ryml::to_csubstr(key)))
			return;
		const std::optional<float> v = parseWholeFloat(nodeVal(node[ryml::to_csubstr(key)]), key);
		if (v.has_value())
			dst = v.value();
		else
			Console.WarningFmt("(VR) ProfileDB: Serial '{}' has an invalid {}; keeping the default.", serial, what);
	}

	std::optional<u32> parseHexU32(const std::string_view str)
	{
		std::string_view hex = str;
		if (hex.size() > 2 && hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X'))
			hex = hex.substr(2);
		std::string_view rest;
		const std::optional<u32> v = StringUtil::FromChars<u32>(hex, 16, &rest);
		if (!v.has_value() || !rest.empty())
			return std::nullopt;
		return v;
	}

	std::optional<u32> parseAddress(const std::string_view str)
	{
		return parseHexU32(str);
	}

	constexpr u32 EE_MAIN_RAM_BYTES = 0x02000000u;
	bool inMainRam(u32 addr, u32 width = 1)
	{
		return static_cast<u64>(addr) + width <= EE_MAIN_RAM_BYTES;
	}

	std::optional<s64> parseSignedOffset(std::string_view str)
	{
		bool neg = false;
		if (!str.empty() && (str[0] == '-' || str[0] == '+'))
		{
			neg = (str[0] == '-');
			str.remove_prefix(1);
		}
		const std::optional<u32> mag = parseHexU32(str);
		if (!mag.has_value())
			return std::nullopt;
		const s64 v = static_cast<s64>(mag.value());
		return neg ? -v : v;
	}

	bool parseAobPattern(std::string_view str, std::vector<u8>& pattern, std::vector<u8>& mask)
	{
		pattern.clear();
		mask.clear();
		size_t i = 0;
		while (i < str.size())
		{
			while (i < str.size() && (str[i] == ' ' || str[i] == '\t'))
				i++;
			if (i >= str.size())
				break;
			size_t j = i;
			while (j < str.size() && str[j] != ' ' && str[j] != '\t')
				j++;
			const std::string_view tok = str.substr(i, j - i);
			i = j;
			if (tok == "??")
			{
				pattern.push_back(0);
				mask.push_back(0);
				continue;
			}
			if (tok.size() != 2)
				return false;
			const std::optional<u32> b = StringUtil::FromChars<u32>(tok, 16);
			if (!b.has_value() || b.value() > 0xFF)
				return false;
			pattern.push_back(static_cast<u8>(b.value()));
			mask.push_back(1);
		}
		return !pattern.empty();
	}

	bool parseGuardList(const std::string_view serial, const ryml::ConstNodeRef& seq,
		const char* what, std::vector<VR::ProfileDB::CameraGuard>& out)
	{
		const size_t before = out.size();
		size_t entries = 0;
		for (const ryml::ConstNodeRef& g : seq.children())
		{
			entries++;
			if (!g.is_map())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a {} that is not a map; skipping it.", serial, what);
				continue;
			}
			const bool chain_form = g.has_child("pointer");
			if (chain_form && g.has_child("address"))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a {} with BOTH address and pointer; skipping it.", serial, what);
				continue;
			}
			const std::optional<u32> addr = g.has_child("address") ? parseAddress(nodeVal(g["address"])) : std::nullopt;
			const std::optional<u32> root = chain_form ? parseAddress(nodeVal(g["pointer"])) : std::nullopt;
			const bool has_eq = g.has_child("equals");
			const bool has_ne = g.has_child("notEquals");
			if (has_eq && has_ne)
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a {} with BOTH equals and notEquals; skipping it.", serial, what);
				continue;
			}
			const std::string_view eq_raw = has_eq ? nodeVal(g["equals"]) : (has_ne ? nodeVal(g["notEquals"]) : std::string_view{});
			const std::optional<u32> eq = (has_eq || has_ne) ? parseHexU32(eq_raw) : std::nullopt;
			if ((!addr.has_value() && !root.has_value()) || !eq.has_value())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a {} with a missing/invalid address/pointer or equals/notEquals; skipping it.", serial, what);
				continue;
			}
			VR::ProfileDB::CameraGuard guard;
			guard.not_equals = has_ne;
			if (g.has_child("width"))
			{
				const std::optional<u32> wdt = StringUtil::FromChars<u32>(nodeVal(g["width"]));
				if (wdt.has_value() && (wdt.value() == 1 || wdt.value() == 2 || wdt.value() == 4))
					guard.width = static_cast<u8>(wdt.value());
			}
			if (chain_form)
			{
				if (!inMainRam(root.value(), 4))
				{
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a {} pointer {:#x} outside main RAM; skipping it.", serial, what, root.value());
					continue;
				}
				constexpr size_t kMaxGuardHops = 4;
				bool ok = true;
				if (g.has_child("derefOffsets"))
				{
					if (!g["derefOffsets"].is_seq())
						ok = false;
					else
					{
						for (const ryml::ConstNodeRef& hn : g["derefOffsets"].children())
						{
							const std::optional<s64> hop = parseSignedOffset(nodeVal(hn));
							if (guard.deref_offsets.size() >= kMaxGuardHops || !hop.has_value() ||
								hop.value() < static_cast<s64>(std::numeric_limits<s32>::min()) ||
								hop.value() > static_cast<s64>(std::numeric_limits<s32>::max()) || (hop.value() & 3) != 0)
							{
								ok = false;
								break;
							}
							guard.deref_offsets.push_back(static_cast<s32>(hop.value()));
						}
					}
				}
				if (ok && g.has_child("offset"))
				{
					const std::optional<s64> off = parseSignedOffset(nodeVal(g["offset"]));
					if (!off.has_value() || off.value() < static_cast<s64>(std::numeric_limits<s32>::min()) ||
						off.value() > static_cast<s64>(std::numeric_limits<s32>::max()))
						ok = false;
					else
						guard.offset = static_cast<s32>(off.value());
				}
				if (!ok)
				{
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a {} with an invalid derefOffsets/offset (max 4 word-aligned hops); skipping it.", serial, what);
					continue;
				}
				guard.is_chain = true;
				guard.pointer_addr = root.value();
			}
			else
			{
				if (!inMainRam(addr.value(), guard.width))
				{
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a {} address {:#x}+{} outside/crossing main RAM; skipping it.", serial, what, addr.value(), guard.width);
					continue;
				}
				guard.ee_address = addr.value();
			}
			guard.equals = eq.value();
			out.push_back(guard);
		}
		return (out.size() - before) == entries;
	}

	std::string readGateList(const std::string_view serial, const ryml::ConstNodeRef& node, const char* key,
		const char* what, std::vector<VR::ProfileDB::CameraGuard>& out)
	{
		const ryml::csubstr k = ryml::to_csubstr(key);
		if (!node.has_child(k))
			return {};
		const ryml::ConstNodeRef list = node[k];
		if (!list.is_seq())
			return fmt::format("`{}` is not a list of guards", key);
		const size_t before = out.size();
		if (!parseGuardList(serial, list, what, out))
			return fmt::format("{} of its {} `{}` guards could not be read (a gate missing a term would act in scenes "
							   "it is not for, menus included)",
				list.num_children() - (out.size() - before), list.num_children(), key);
		return {};
	}

	std::optional<VR::ProfileDB::CameraEncoding> parseCameraEncoding(const std::string_view s)
	{
		using VR::ProfileDB::CameraEncoding;
		if (StringUtil::compareNoCase(s, "f32"))
			return CameraEncoding::F32;
		if (StringUtil::compareNoCase(s, "s16.12"))
			return CameraEncoding::S16_12;
		if (StringUtil::compareNoCase(s, "s32angle"))
			return CameraEncoding::S32Angle;
		return std::nullopt;
	}

	std::optional<VR::ProfileDB::CameraSource> parseCameraSource(const std::string_view s)
	{
		using VR::ProfileDB::CameraSource;
		if (StringUtil::compareNoCase(s, "constant"))
			return CameraSource::Constant;
		if (StringUtil::compareNoCase(s, "head_yaw"))
			return CameraSource::HeadYaw;
		if (StringUtil::compareNoCase(s, "head_pitch"))
			return CameraSource::HeadPitch;
		if (StringUtil::compareNoCase(s, "head_roll"))
			return CameraSource::HeadRoll;
		if (StringUtil::compareNoCase(s, "head_x"))
			return CameraSource::HeadX;
		if (StringUtil::compareNoCase(s, "head_y"))
			return CameraSource::HeadY;
		if (StringUtil::compareNoCase(s, "head_z"))
			return CameraSource::HeadZ;
		return std::nullopt;
	}

	std::optional<VR::ProfileDB::CameraCompose> parseCameraCompose(const std::string_view s)
	{
		using VR::ProfileDB::CameraCompose;
		if (StringUtil::compareNoCase(s, "absolute"))
			return CameraCompose::Absolute;
		if (StringUtil::compareNoCase(s, "delta") || StringUtil::compareNoCase(s, "deltaRotation"))
			return CameraCompose::Delta;
		if (StringUtil::compareNoCase(s, "anchored"))
			return CameraCompose::Anchored;
		return std::nullopt;
	}

	std::optional<VR::ProfileDB::CameraWrap> parseCameraWrap(const std::string_view s)
	{
		using VR::ProfileDB::CameraWrap;
		if (StringUtil::compareNoCase(s, "none"))
			return CameraWrap::None;
		if (StringUtil::compareNoCase(s, "deg360"))
			return CameraWrap::Deg360;
		return std::nullopt;
	}

	void parseWrites(const std::string_view serial, const ryml::ConstNodeRef& cnode, VR::ProfileDB::CameraProfile& cam)
	{
		using namespace VR::ProfileDB;
		for (const ryml::ConstNodeRef& w : cnode["writes"].children())
		{
			if (!w.is_map())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.writes has a non-map op; skipping it.", serial);
				continue;
			}

			const std::optional<u32> addr = w.has_child("address") ? parseAddress(nodeVal(w["address"])) : std::nullopt;
			const std::optional<CameraEncoding> enc = w.has_child("encoding") ? parseCameraEncoding(nodeVal(w["encoding"])) : std::nullopt;
			const std::optional<CameraSource> src = w.has_child("source") ? parseCameraSource(nodeVal(w["source"])) : std::nullopt;
			if (!addr.has_value() || !enc.has_value() || !src.has_value())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a camera write op with a missing/invalid address, encoding, or source; skipping it.", serial);
				continue;
			}

			CameraWriteOp op;
			op.ee_address = addr.value();
			op.encoding = enc.value();
			op.source = src.value();
			if (w.has_child("relative"))
				op.relative = StringUtil::compareNoCase(nodeVal(w["relative"]), "true");
			if (w.has_child("compose"))
			{
				const std::optional<CameraCompose> comp = parseCameraCompose(nodeVal(w["compose"]));
				if (comp.has_value())
					op.compose = comp.value();
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a camera write op with an invalid compose; keeping absolute.", serial);
			}
			if (w.has_child("wrap"))
			{
				const std::optional<CameraWrap> wr = parseCameraWrap(nodeVal(w["wrap"]));
				if (wr.has_value())
					op.wrap = wr.value();
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a camera write op with an invalid wrap; keeping none.", serial);
			}
			if ((op.compose == CameraCompose::Delta || op.compose == CameraCompose::Anchored) &&
				op.source == CameraSource::Constant)
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a delta/anchored camera write op with a constant source (the head term is always zero); skipping it.", serial);
				continue;
			}
			readOptionalFloat(serial, w, "scale", "camera op scale", op.scale);
			readOptionalFloat(serial, w, "bias", "camera op bias", op.bias);
			readOptionalFloat(serial, w, "clampMin", "camera op clampMin", op.clamp_min);
			readOptionalFloat(serial, w, "clampMax", "camera op clampMax", op.clamp_max);
			readOptionalFloat(serial, w, "axisSign", "camera op axisSign", op.axis_sign);
			if (w.has_child("whileProjected"))
			{
				// PSXR: world projection is not ported; an op that only acts while projected never acts.
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera write op uses whileProjected (world projection is not in PSXR); skipping it.", serial);
				continue;
			}
			if (w.has_child("anchorHead"))
				op.anchor_head = !StringUtil::compareNoCase(nodeVal(w["anchorHead"]), "false");
			// PSXR: `angles: head|fitted` picks raw or display-fitted head angles in PenguinScreen2; PSXR has no
			// display fit (the headset's own projection is the screen), so both are the raw head angles.
			if (!op.relative && !inMainRam(op.ee_address))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera write address {:#x} is outside main RAM; skipping it.", serial, op.ee_address);
				continue;
			}
			if (const std::string why = readGateList(serial, w, "when", "camera write when-guard", op.when); !why.empty())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera write at {:#x} DROPPED: {}.", serial, op.ee_address, why);
				continue;
			}
			cam.writes.push_back(op);
		}
	}

	void parseMatrixWrites(const std::string_view serial, const ryml::ConstNodeRef& cnode, VR::ProfileDB::CameraProfile& cam)
	{
		using namespace VR::ProfileDB;
		for (const ryml::ConstNodeRef& m : cnode["matrixWrites"].children())
		{
			if (!m.is_map())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.matrixWrites has a non-map op; skipping it.", serial);
				continue;
			}
			const std::optional<u32> addr = m.has_child("address") ? parseAddress(nodeVal(m["address"])) : std::nullopt;
			if (!addr.has_value())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a camera matrix op with a missing/invalid address; skipping it.", serial);
				continue;
			}
			CameraMatrixOp op;
			op.ee_address = addr.value();
			if (m.has_child("relative"))
				op.relative = StringUtil::compareNoCase(nodeVal(m["relative"]), "true");
			if (m.has_child("order"))
			{
				const std::string_view o = nodeVal(m["order"]);
				if (StringUtil::compareNoCase(o, "pre"))
					op.order = MatrixComposeOrder::Pre;
				else if (StringUtil::compareNoCase(o, "post"))
					op.order = MatrixComposeOrder::Post;
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera matrix op has an invalid order; keeping pre.", serial);
			}
			if (m.has_child("compose"))
			{
				const std::string_view c = nodeVal(m["compose"]);
				if (StringUtil::compareNoCase(c, "anchored"))
					op.anchored = true;
				else if (StringUtil::compareNoCase(c, "delta"))
					op.anchored = false;
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera matrix op has an invalid compose (delta|anchored); keeping delta.", serial);
			}
			if (m.has_child("transposeAddress"))
			{
				const std::optional<u32> taddr = parseAddress(nodeVal(m["transposeAddress"]));
				if (taddr.has_value())
				{
					op.transpose_address = taddr.value();
					op.also_transpose = true;
				}
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera matrix op has an invalid transposeAddress; ignoring it.", serial);
			}
			for (auto [key, sign] : {std::pair<const char*, float*>{"axisSignYaw", &op.axis_sign_yaw},
					 {"axisSignPitch", &op.axis_sign_pitch}, {"axisSignRoll", &op.axis_sign_roll}})
			{
				if (!m.has_child(ryml::to_csubstr(key)))
					continue;
				const std::optional<float> v = parseWholeFloat(nodeVal(m[ryml::to_csubstr(key)]), key);
				if (v.has_value())
					*sign = v.value();
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has an invalid camera matrix {}; keeping the default.", serial, key);
			}
			struct ClampPair
			{
				const char* lo_key;
				const char* hi_key;
				float* lo;
				float* hi;
			};
			const ClampPair pairs[] = {
				{"yawMin", "yawMax", &op.yaw_min_deg, &op.yaw_max_deg},
				{"pitchMin", "pitchMax", &op.pitch_min_deg, &op.pitch_max_deg},
				{"rollMin", "rollMax", &op.roll_min_deg, &op.roll_max_deg},
			};
			for (const ClampPair& cp : pairs)
			{
				if (!m.has_child(ryml::to_csubstr(cp.lo_key)) && !m.has_child(ryml::to_csubstr(cp.hi_key)))
					continue;
				float lo = *cp.lo, hi = *cp.hi;
				readOptionalFloat(serial, m, cp.lo_key, "camera matrix clamp", lo);
				readOptionalFloat(serial, m, cp.hi_key, "camera matrix clamp", hi);
				const bool lo_given = m.has_child(ryml::to_csubstr(cp.lo_key)), hi_given = m.has_child(ryml::to_csubstr(cp.hi_key));
				const bool wraps = (cp.lo == &op.yaw_min_deg) || (cp.lo == &op.roll_min_deg);
				std::string why;
				if (wraps && lo_given != hi_given)
					why = "is one-sided on a wrapped axis: yaw and roll need both limits";
				else if ((lo_given && !std::isfinite(lo)) || (hi_given && !std::isfinite(hi)))
					why = "is not finite";
				else if ((lo_given && std::fabs(lo) > 180.0f) || (hi_given && std::fabs(hi) > 180.0f))
					why = "is outside -180..180 degrees";
				else if (lo > hi)
					why = "has a minimum greater than its maximum";
				else if (lo > 0.0f || hi < 0.0f)
					why = "does not contain 0, the recentered pose";
				if (!why.empty())
				{
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera matrix clamp {}/{} ({:g}, {:g}) {}; that axis is left unclamped.",
						serial, cp.lo_key, cp.hi_key, lo, hi, why);
					continue;
				}
				*cp.lo = lo;
				*cp.hi = hi;
			}
			if (!op.relative && !inMainRam(op.ee_address))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera matrix address {:#x} is outside main RAM; skipping it.", serial, op.ee_address);
				continue;
			}
			if (!op.relative && op.also_transpose && !inMainRam(op.transpose_address))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera matrix transpose address {:#x} is outside main RAM; skipping it.", serial, op.transpose_address);
				continue;
			}
			if (const std::string why = readGateList(serial, m, "when", "camera matrix when-guard", op.when); !why.empty())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera matrix write at {:#x} DROPPED: {}.", serial, op.ee_address, why);
				continue;
			}
			cam.matrix_writes.push_back(op);
		}
	}

	// PSXR: camera.headBasis (see CameraHeadBasisOp).
	void parseHeadBasis(const std::string_view serial, const ryml::ConstNodeRef& cnode, VR::ProfileDB::CameraProfile& cam)
	{
		using namespace VR::ProfileDB;
		for (const ryml::ConstNodeRef& n : cnode["headBasis"].children())
		{
			if (!n.is_map())
				continue;
			const std::optional<u32> addr = n.has_child("address") ? parseAddress(nodeVal(n["address"])) : std::nullopt;
			if (!addr.has_value() || !inMainRam(addr.value(), 48) || (addr.value() & 15) != 0)
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.headBasis needs a 16-byte aligned address in main RAM; skipping it.", serial);
				continue;
			}
			CameraHeadBasisOp op;
			op.address = addr.value();
			if (n.has_child("counter"))
			{
				const std::optional<u32> c = parseAddress(nodeVal(n["counter"]));
				if (c.has_value() && inMainRam(c.value(), 4) && (c.value() & 3) == 0)
					op.counter_address = c.value();
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.headBasis counter is not a word in main RAM; ignoring it.", serial);
			}
			const auto extra = [&](const char* key, u32 bytes, u32& dst) {
				if (!n.has_child(ryml::to_csubstr(key)))
					return;
				const std::optional<u32> a = parseAddress(nodeVal(n[ryml::to_csubstr(key)]));
				if (a.has_value() && inMainRam(a.value(), bytes) && (a.value() & 3) == 0)
					dst = a.value();
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.headBasis {} is not in main RAM; ignoring it.", serial, key);
			};
			extra("pullback", 4, op.pullback_address);
			extra("pullbackKept", CameraHeadBasisOp::kPullbackKeptBytes, op.pullback_kept_address);
			readOptionalFloat(serial, n, "axisSignYaw", "camera.headBasis axisSignYaw", op.axis_sign_yaw);
			readOptionalFloat(serial, n, "axisSignPitch", "camera.headBasis axisSignPitch", op.axis_sign_pitch);
			readOptionalFloat(serial, n, "axisSignRoll", "camera.headBasis axisSignRoll", op.axis_sign_roll);
			if (const std::string why = readGateList(serial, n, "when", "camera.headBasis when-guard", op.when); !why.empty())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.headBasis DROPPED: {}.", serial, why);
				continue;
			}
			cam.head_basis.push_back(op);
		}
	}

	// PSXR: camera.lens (see CameraLens).
	// PSXR: camera.vu1. False: something in it isn't right, and nothing of it may be used.
	bool parseVu1(const ryml::ConstNodeRef& list, std::vector<VR::ProfileDB::CameraVu1Patch>& out)
	{
		using Code = VR::ProfileDB::CameraVu1Patch::Code;
		constexpr u32 micro_bytes = 0x4000;
		const auto code = [&](const ryml::ConstNodeRef& n, Code& c) {
			if (!n.is_map() || !n.has_child("micro") || !n.has_child("words") || !n["words"].is_seq())
				return false;
			const std::optional<u32> at = parseHexU32(nodeVal(n["micro"]));
			for (const ryml::ConstNodeRef& w : n["words"].children())
			{
				const std::optional<u32> word = parseHexU32(nodeVal(w));
				if (!word.has_value())
					return false;
				c.words.push_back(word.value());
			}
			c.micro = at.value_or(micro_bytes);
			return (c.micro & 7) == 0 && !c.words.empty() && (c.words.size() & 1) == 0 && c.words.size() * 4 <= micro_bytes &&
			       c.micro + c.words.size() * 4 <= micro_bytes;
		};
		if (!list.is_seq())
			return false;
		for (const ryml::ConstNodeRef& n : list.children())
		{
			VR::ProfileDB::CameraVu1Patch p;
			if (!code(n, p.code) || !n.has_child("match") || !n["match"].is_seq() || n["match"].num_children() == 0)
				return false;
			for (const ryml::ConstNodeRef& m : n["match"].children())
			{
				Code& c = p.match.emplace_back();
				if (!code(m, c) || (c.micro < p.code.micro + p.code.words.size() * 4 && p.code.micro < c.micro + c.words.size() * 4))
					return false;
			}
			out.push_back(std::move(p));
		}
		return true;
	}

	void parseLens(const std::string_view serial, const ryml::ConstNodeRef& n, VR::ProfileDB::CameraProfile& cam)
	{
		using namespace VR::ProfileDB;
		CameraLens lens;
		const auto address = [&](const char* key, u32& dst) {
			if (!n.has_child(ryml::to_csubstr(key)))
				return;
			const std::optional<u32> a = parseAddress(nodeVal(n[ryml::to_csubstr(key)]));
			if (a.has_value() && inMainRam(a.value(), 4) && (a.value() & 3) == 0)
				dst = a.value();
			else
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.lens {} is not a word in main RAM; ignoring it.", serial, key);
		};
		address("fovAddress", lens.fov_address);
		address("aspectAddress", lens.aspect_address);
		address("scaleAddress", lens.scale_address);
		readOptionalFloat(serial, n, "fov", "camera.lens fov", lens.fov_deg);
		readOptionalFloat(serial, n, "aspect", "camera.lens aspect", lens.aspect);
		readOptionalFloat(serial, n, "unitsPerMetre", "camera.lens unitsPerMetre", lens.units_per_metre);
		if (!(lens.units_per_metre >= 0.0f && lens.units_per_metre < 100000.0f))
			lens.units_per_metre = 0.0f;
		readOptionalFloat(serial, n, "depthNear", "camera.lens depthNear", lens.depth_near);
		if (!(lens.depth_near >= 0.0f && lens.depth_near < 10.0f))
			lens.depth_near = 0.0f;
		if (n.has_child("model"))
		{
			address("readback", lens.invtan_address);
			readOptionalFloat(serial, n, "tanX", "camera.lens tanX", lens.tan_x);
			readOptionalFloat(serial, n, "tanY", "camera.lens tanY", lens.tan_y);
			if (!StringUtil::compareNoCase(nodeVal(n["model"]), "invtan") || !lens.invtan_address ||
				!(lens.tan_x > 0.0f && lens.tan_x < 10.0f) || !(lens.tan_y > 0.0f && lens.tan_y < 10.0f))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.lens model needs to be invtan, with readback, tanX and tanY; ignoring it.", serial);
				return;
			}
			cam.lens = lens;
			return;
		}
		if (!lens.fov_address && !(lens.fov_deg > 1.0f && lens.fov_deg < 179.0f))
		{
			Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.lens has no fovAddress or fov; ignoring it.", serial);
			return;
		}
		cam.lens = lens;
	}

	std::optional<u8> parseRegister(const std::string_view text)
	{
		static const char* const names[32] = {"zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2",
			"t3", "t4", "t5", "t6", "t7", "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1",
			"gp", "sp", "fp", "ra"};
		for (u8 i = 0; i < 32; i++)
		{
			if (StringUtil::compareNoCase(text, names[i]))
				return i;
		}
		const std::optional<u32> n = StringUtil::FromChars<u32>(text);
		if (n.has_value() && n.value() <= 31)
			return static_cast<u8>(n.value());
		return std::nullopt;
	}

	// directLook's aim, as PenguinScreen2 reads it. The text returned says why it can't be used; empty: read.
	std::string parseDirectLook(const std::string_view serial, const ryml::ConstNodeRef& dnode, VR::ProfileDB::CameraDirectLook& dl)
	{
		if (!dnode.is_map())
			return "it is not a map";
		if (dnode.has_child("yaw") || dnode.has_child("pitch") || !dnode.has_child("aim") || !dnode["aim"].is_map())
			return "PSXR drives its `aim` lever only";
		const ryml::ConstNodeRef n = dnode["aim"];
		if (n.has_child("caller") || n.has_child("callerAt"))
			return "PSXR has no `caller`";
		if (dnode.has_child("angles") && !StringUtil::compareNoCase(nodeVal(dnode["angles"]), "head"))
			return "PSXR has no `angles` but head";
		const std::optional<u32> hook = n.has_child("hook") ? parseAddress(nodeVal(n["hook"])) : std::nullopt;
		const std::optional<u32> expect = n.has_child("expect") ? parseHexU32(nodeVal(n["expect"])) : std::nullopt;
		if (!hook.has_value() || hook.value() == 0 || (hook.value() & 3) != 0 || !inMainRam(hook.value(), 4))
			return "aim needs `hook`, the address of an instruction";
		if (!expect.has_value() || expect.value() == 0)
			return "aim needs `expect`, the instruction word the game holds at the hook";
		dl.hook_address = hook.value();
		dl.expect = expect.value();

		const bool has_dir = n.has_child("direction");
		const bool has_eye = n.has_child("eye"), has_target = n.has_child("target");
		if (has_dir == (has_eye || has_target) || has_eye != has_target)
			return "aim needs either `direction` or `eye` and `target`";
		const std::optional<u8> r = parseRegister(nodeVal(n[has_dir ? "direction" : "target"]));
		const std::optional<u8> e = has_eye ? parseRegister(nodeVal(n["eye"])) : std::optional<u8>(static_cast<u8>(0));
		if (!r.has_value() || r.value() == 0 || !e.has_value() || (has_eye && e.value() == 0) || r.value() == e.value())
			return "aim's registers are not two different integer registers (fp, a1, ... or 1..31)";
		dl.reg = r.value();
		dl.eye_reg = e.value();

		if (n.has_child("axes"))
		{
			const std::string_view a = nodeVal(n["axes"]);
			if (StringUtil::compareNoCase(a, "yaw"))
				dl.carry_pitch = false;
			else if (StringUtil::compareNoCase(a, "pitch"))
				dl.carry_yaw = false;
			else if (!StringUtil::compareNoCase(a, "both"))
				return fmt::format("aim axes \"{}\" is not yaw, pitch or both", a);
		}
		readOptionalFloat(serial, n, "yawSign", "camera.directLook yawSign", dl.yaw_sign);
		readOptionalFloat(serial, n, "pitchSign", "camera.directLook pitchSign", dl.pitch_sign);
		readOptionalFloat(serial, n, "maxYawDeg", "camera.directLook maxYawDeg", dl.max_yaw_deg);
		readOptionalFloat(serial, n, "maxPitchDeg", "camera.directLook maxPitchDeg", dl.max_pitch_deg);
		if (std::fabs(dl.yaw_sign) != 1.0f || std::fabs(dl.pitch_sign) != 1.0f)
			return "aim yawSign and pitchSign must be 1 or -1";
		if (!(dl.max_yaw_deg > 0.0f && dl.max_yaw_deg <= 180.0f) || !(dl.max_pitch_deg > 0.0f && dl.max_pitch_deg <= 89.0f))
			return "aim maxYawDeg (up to 180) or maxPitchDeg (up to 89) is out of range";

		if (dnode.has_child("frameAge"))
		{
			const std::optional<u32> age = StringUtil::FromChars<u32>(nodeVal(dnode["frameAge"]));
			if (!age.has_value() || age.value() > VR::ProfileDB::CameraDirectLook::kMaxFrameAge)
				return fmt::format("frameAge is not 0 to {}", VR::ProfileDB::CameraDirectLook::kMaxFrameAge);
			dl.frame_age = age.value();
		}
		if (dnode.has_child("hudShow"))
		{
			const ryml::ConstNodeRef show = dnode["hudShow"];
			const auto word = [&](const char* key) -> std::optional<u32> {
				const ryml::csubstr k = ryml::to_csubstr(key);
				if (!show.is_map() || !show.has_child(k))
					return std::nullopt;
				std::string_view v = nodeVal(show[k]);
				if (!v.starts_with("0x") && !v.starts_with("0X"))
					return std::nullopt;
				return StringUtil::FromChars<u32>(v.substr(2), 16);
			};
			const std::optional<u32> address = word("address"), expect = word("expect"), value = word("value");
			if (!address.has_value() || !expect.has_value() || !value.has_value() || (address.value() & 3) != 0 ||
				address.value() < 0x00100000 || address.value() >= 0x02000000 || expect.value() == value.value())
				return "hudShow needs an address, expect and value in hex";
			dl.show_address = address.value();
			dl.show_expect = expect.value();
			dl.show_value = value.value();
		}
		if (dnode.has_child("hudStay"))
		{
			const ryml::ConstNodeRef box = dnode["hudStay"];
			if (!box.is_seq() || box.num_children() != 4)
				return "hudStay is not [left, top, right, bottom]";
			for (int i = 0; i < 4; i++)
			{
				const std::optional<u32> at = StringUtil::FromChars<u32>(nodeVal(box[i]));
				if (!at.has_value() || at.value() > 100)
					return "hudStay is not in percent, 0 to 100";
				dl.hud_stay |= at.value() << (8 * i);
			}
		}
		if (dnode.has_child("hudMarkers"))
		{
			const ryml::ConstNodeRef size = dnode["hudMarkers"];
			if (!size.is_seq() || size.num_children() != 2)
				return "hudMarkers is not [least, most]";
			const std::optional<u32> least = StringUtil::FromChars<u32>(nodeVal(size[0])), most = StringUtil::FromChars<u32>(nodeVal(size[1]));
			if (!least.has_value() || !most.has_value() || least.value() < 1 || most.value() < least.value() || most.value() > 255)
				return "hudMarkers is not two sizes in pixels, 1 to 255";
			dl.hud_markers = least.value() | (most.value() << 8);
		}
		if (std::string why = readGateList(serial, dnode, "when", "camera.directLook when-guard", dl.when); !why.empty())
			return why;
		if (dl.when.size() > static_cast<size_t>(VR::ExecHook::kGates))
			return fmt::format("it has more than {} `when` guards", VR::ExecHook::kGates);
		for (const VR::ProfileDB::CameraGuard& g : dl.when)
		{
			if (g.is_chain)
				return "a `when` guard goes through a pointer, which the hook can't follow";
		}
		return {};
	}

	// The lever and scene of a `fov` block that PSXR can hold: a plain f32 with an invtan calibration, aimed at the screen.
	std::optional<VR::ProfileDB::LensLever> parseLensLever(const std::string_view serial, const ryml::ConstNodeRef& fov)
	{
		if (!fov.is_map() || !fov.has_child("levers") || !fov["levers"].is_seq() || !fov.has_child("scenes") || !fov["scenes"].is_seq())
			return std::nullopt;
		const auto text = [](const ryml::ConstNodeRef& n, const char* key) {
			const ryml::csubstr k = ryml::to_csubstr(key);
			return n.is_map() && n.has_child(k) ? nodeVal(n[k]) : std::string_view();
		};
		for (const ryml::ConstNodeRef& scene : fov["scenes"].children())
		{
			if (!StringUtil::compareNoCase(text(scene, "target"), "screen"))
				continue;
			for (const ryml::ConstNodeRef& n : fov["levers"].children())
			{
				if (text(n, "name").empty() || text(n, "name") != text(scene, "lever"))
					continue;
				const std::optional<u32> address = parseAddress(text(n, "address"));
				const bool plain = !n.has_child("base") && !n.has_child("rates") &&
				                   (!n.has_child("encoding") || StringUtil::compareNoCase(text(n, "encoding"), "f32"));
				if (!plain || !address.has_value() || !inMainRam(address.value(), 4) || (address.value() & 3) != 0 ||
					!n.has_child("calibration") ||
					(!StringUtil::compareNoCase(text(n["calibration"], "model"), "invtan") &&
						!StringUtil::compareNoCase(text(n["calibration"], "model"), "angle")) ||
					!n["calibration"].has_child("pairs") || !n["calibration"]["pairs"].is_seq())
					continue;
				VR::ProfileDB::LensLever lever;
				lever.address = address.value();
				lever.angle = StringUtil::compareNoCase(text(n["calibration"], "model"), "angle");
				bool pairs_ok = true;
				for (const ryml::ConstNodeRef& p : n["calibration"]["pairs"].children())
				{
					const bool two = p.is_seq() && p.num_children() == 2;
					const std::optional<float> c = two ? parseWholeFloat(nodeVal(p[0]), "fov pair") : std::nullopt;
					const std::optional<float> d = two ? parseWholeFloat(nodeVal(p[1]), "fov pair") : std::nullopt;
					if (c.has_value() && d.has_value())
						lever.pairs.emplace_back(c.value(), d.value());
					else
						pairs_ok = false;
				}
				// Without its guards the lens would change in every scene.
				if (!pairs_ok || !VR::FitLens(lever) || !readGateList(serial, scene, "when", "fov when-guard", lever.when).empty() ||
					lever.when.empty())
					continue;
				return lever;
			}
		}
		Console.WarningFmt("(VR) ProfileDB: Serial '{}' fov has no lever PSXR can hold; the game keeps its own lens.", serial);
		return std::nullopt;
	}

	bool parseBase(const std::string_view serial, const ryml::ConstNodeRef& bnode, VR::ProfileDB::CameraBase& base)
	{
		bool base_ok = false;
		if (bnode.has_child("indexed"))
		{
			// PSXR: the indexed base is not ported (no shipped profile uses it).
			Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.base indexed mode is not in PSXR; ignoring the base.", serial);
			return false;
		}
		else if (bnode.has_child("pointer"))
		{
			const std::optional<u32> ptr = parseAddress(nodeVal(bnode["pointer"]));
			if (ptr.has_value() && !inMainRam(ptr.value(), 4))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.base pointer {:#x} is outside main RAM; ignoring the base.",
					serial, ptr.value());
			}
			else if (ptr.has_value())
			{
				base.is_pointer = true;
				base.pointer_addr = ptr.value();
				base_ok = true;
				if (bnode.has_child("derefOffsets"))
				{
					constexpr size_t kMaxDerefHops = 4;
					if (!bnode["derefOffsets"].is_seq())
						base_ok = false;
					else
					{
						for (const ryml::ConstNodeRef& hn : bnode["derefOffsets"].children())
						{
							const std::optional<s64> hop = parseSignedOffset(nodeVal(hn));
							if (base.deref_offsets.size() >= kMaxDerefHops || !hop.has_value() ||
								hop.value() < static_cast<s64>(std::numeric_limits<s32>::min()) ||
								hop.value() > static_cast<s64>(std::numeric_limits<s32>::max()) || (hop.value() & 3) != 0)
							{
								base_ok = false;
								break;
							}
							base.deref_offsets.push_back(static_cast<s32>(hop.value()));
						}
					}
				}
			}
		}
		else
		{
			base_ok = bnode.has_child("pattern") &&
					  parseAobPattern(nodeVal(bnode["pattern"]), base.pattern, base.mask);
		}
		if (base_ok && !base.is_pointer && bnode.has_child("range") && bnode["range"].is_seq() && bnode["range"].num_children() == 2)
		{
			const std::optional<u32> lo = parseHexU32(nodeVal(bnode["range"][0]));
			const std::optional<u32> hi = parseHexU32(nodeVal(bnode["range"][1]));
			if (lo.has_value() && hi.has_value() && lo.value() < hi.value())
			{
				base.scan_start = lo.value();
				base.scan_end = hi.value();
			}
			else
				base_ok = false;
		}
		if (base_ok && bnode.has_child("offset"))
		{
			const std::optional<s64> off = parseSignedOffset(nodeVal(bnode["offset"]));
			if (off.has_value())
				base.base_offset = off.value();
			else
				base_ok = false;
		}
		if (base_ok && bnode.has_child("validate") && bnode["validate"].is_map())
		{
			const ryml::ConstNodeRef vnode = bnode["validate"];
			const std::optional<s64> voff =
				vnode.has_child("offset") ? parseSignedOffset(nodeVal(vnode["offset"])) : std::nullopt;
			const std::optional<u32> veq = vnode.has_child("equals") ? parseHexU32(nodeVal(vnode["equals"])) : std::nullopt;
			if (voff.has_value() && veq.has_value())
			{
				base.has_validate = true;
				base.validate_offset = voff.value();
				base.validate_equals = veq.value();
			}
			else
				base_ok = false;
		}
		if (base_ok && base.is_pointer && !base.deref_offsets.empty() && !base.has_validate)
		{
			Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.base uses derefOffsets without a `validate` block; "
							   "a pointer chain needs a guard word on the final object. Ignoring the whole base.", serial);
			base_ok = false;
		}
		return base_ok;
	}

	std::optional<VR::ProfileDB::CameraProfile> parseCamera(const std::string_view serial, const ryml::ConstNodeRef& cnode)
	{
		using namespace VR::ProfileDB;
		CameraProfile cam;

		if (cnode.has_child("writes") && cnode["writes"].is_seq())
			parseWrites(serial, cnode, cam);
		if (cnode.has_child("matrixWrites") && cnode["matrixWrites"].is_seq())
			parseMatrixWrites(serial, cnode, cam);
		if (cnode.has_child("headBasis") && cnode["headBasis"].is_seq())
			parseHeadBasis(serial, cnode, cam);
		if (cnode.has_child("lens") && cnode["lens"].is_map())
			parseLens(serial, cnode["lens"], cam);

		if (cnode.has_child("base") && cnode["base"].is_map())
		{
			CameraBase base;
			if (parseBase(serial, cnode["base"], base))
				cam.base = std::move(base);
			else
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera.base is malformed; ignoring it (relative ops will not fire).", serial);
		}

		if (const std::string why = readGateList(serial, cnode, "guards", "camera guard", cam.guards); !why.empty())
		{
			Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera block DROPPED: {}.", serial, why);
			return std::nullopt;
		}

		if (cnode.has_child("silence") && cnode["silence"].is_seq())
		{
			for (const ryml::ConstNodeRef& sn : cnode["silence"].children())
			{
				if (!sn.is_map())
					continue;
				const std::optional<u32> addr = sn.has_child("address") ? parseAddress(nodeVal(sn["address"])) : std::nullopt;
				const std::optional<u32> von = sn.has_child("on") ? parseHexU32(nodeVal(sn["on"])) : std::nullopt;
				const std::optional<u32> voff = sn.has_child("off") ? parseHexU32(nodeVal(sn["off"])) : std::nullopt;
				if (!addr.has_value() || !von.has_value() || !voff.has_value())
				{
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a camera silence op with a missing/invalid address/on/off; skipping it.", serial);
					continue;
				}
				if (!inMainRam(addr.value(), 4))
				{
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a camera silence address {:#x} outside main RAM; skipping it.", serial, addr.value());
					continue;
				}
				cam.silence.push_back(CameraSilence{addr.value(), von.value(), voff.value()});
			}
		}

		if (cnode.has_child("vu1"))
		{
			// Half of these would leave the game's tables pointing at nothing: all of the block or none.
			if (!parseVu1(cnode["vu1"], cam.vu1))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera block DROPPED: a vu1 entry could not be read.", serial);
				return std::nullopt;
			}
		}

		if (cnode.has_child("follow"))
		{
			const ryml::ConstNodeRef& f = cnode["follow"];
			CameraFollow follow;
			const std::optional<u32> counter = f.is_map() && f.has_child("counter") ? parseAddress(nodeVal(f["counter"])) : std::nullopt;
			const std::optional<u32> age = f.is_map() && f.has_child("frameAge") ? StringUtil::FromChars<u32>(nodeVal(f["frameAge"])) : std::nullopt;
			if (!counter.has_value() || !inMainRam(counter.value(), 4) || (counter.value() & 3) != 0 || !age.has_value() ||
				age.value() > CameraDirectLook::kMaxFrameAge || !readGateList(serial, f, "when", "follow when-guard", follow.when).empty() ||
				follow.when.empty())
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera block DROPPED: follow needs when, a counter and a frameAge.", serial);
				return std::nullopt;
			}
			follow.counter_address = counter.value();
			follow.frame_age = age.value();
			follow.hud_all = f.has_child("hudAll") && nodeVal(f["hudAll"]) == "true";
			if (f.has_child("mirror"))
			{
				const ryml::ConstNodeRef m = f["mirror"];
				const auto number = [](const ryml::ConstNodeRef& n) { return StringUtil::FromChars<float>(nodeVal(n)); };
				const std::optional<u32> back = m.is_map() && m.has_child("takesBack") ? StringUtil::FromChars<u32>(nodeVal(m["takesBack"])) : std::nullopt;
				const std::optional<float> turn = m.is_map() && m.has_child("turn") ? number(m["turn"]) : std::nullopt;
				const auto list = [&](const char* key, size_t n) {
					const ryml::csubstr k = ryml::to_csubstr(key);
					return m.is_map() && m.has_child(k) && m[k].is_seq() && m[k].num_children() == n;
				};
				bool good = back.has_value() && back.value() <= CameraDirectLook::kMaxFrameAge &&
				            turn.has_value() && list("centre", 3) && list("size", 2) && list("screen", 4);
				float at[9] = {};
				for (size_t i = 0; good && i < 9; i++)
				{
					const std::optional<float> v = number(i < 3 ? m["centre"][i] : i < 5 ? m["size"][i - 3] : m["screen"][i - 5]);
					good = v.has_value();
					at[i] = v.value_or(0.0f);
				}
				if (good && at[7] > at[5] && at[8] > at[6])
				{
					follow.has_mirror = true;
					follow.mirror = {{at[0], at[1], at[2]}, at[3], at[4], turn.value(), {at[5], at[6], at[7], at[8]}};
					follow.mirror_takes_back = back.value();
				}
				else // the mirror stays where the game puts it
					Console.WarningFmt("(VR) ProfileDB: Serial '{}': follow's mirror could not be read; leaving it out.", serial);
			}
			if (f.has_child("hudTrim") && f["hudTrim"].is_seq())
			{
				for (const ryml::ConstNodeRef& t : f["hudTrim"].children())
				{
					const auto list = [&](const char* key, float* out, size_t n) {
						const ryml::csubstr k = ryml::to_csubstr(key);
						if (!t.is_map() || !t.has_child(k) || !t[k].is_seq() || t[k].num_children() != n)
							return false;
						for (size_t i = 0; i < n; i++)
						{
							const std::optional<float> v = StringUtil::FromChars<float>(nodeVal(t[k][i]));
							if (!v.has_value())
								return false;
							out[i] = v.value();
						}
						return true;
					};
					VR::HudTrim trim;
					trim.stays = t.is_map() && t.has_child("move");
					trim.early = t.is_map() && t.has_child("early") && nodeVal(t["early"]) == "true";
					if (follow.hud_trims.size() < VR::kHudTrims && list("box", trim.box.data(), 4) && list("z", trim.z.data(), 2) &&
						(!trim.stays || list("move", trim.move.data(), 2)))
						follow.hud_trims.push_back(trim);
					else // that piece stays where the game puts it
						Console.WarningFmt("(VR) ProfileDB: Serial '{}': a hudTrim could not be read; leaving it out.", serial);
				}
			}
			if (f.has_child("steer"))
			{
				const ryml::ConstNodeRef s = f["steer"];
				const auto number = [&](const char* key) {
					const ryml::csubstr k = ryml::to_csubstr(key);
					return s.is_map() && s.has_child(k) ? StringUtil::FromChars<float>(nodeVal(s[k])) : std::nullopt;
				};
				const std::optional<float> dead = number("dead"), power = number("power"), feel = number("feel");
				if (dead.has_value() && power.has_value() && feel.has_value() && dead.value() >= 0.0f && dead.value() < 0.9f &&
					power.value() >= 0.2f && power.value() <= 6.0f && feel.value() >= 0.2f && feel.value() <= 6.0f)
					follow.steer = VR::StickCurve{dead.value(), power.value(), feel.value()};
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}': follow's steer could not be read; leaving it out.", serial);
			}
			cam.follow = std::move(follow);
		}

		if (cnode.has_child("codeHooks") && cnode["codeHooks"].is_seq())
		{
			const auto readReg = [&](const ryml::ConstNodeRef& n, const char* key, u8& dst) {
				if (!n.has_child(ryml::to_csubstr(key)))
					return;
				const std::optional<u32> r = StringUtil::FromChars<u32>(nodeVal(n[ryml::to_csubstr(key)]));
				if (r.has_value() && r.value() <= 31)
					dst = static_cast<u8>(r.value());
				else
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' codeHook has an out-of-range {} (need 0..31); keeping the default.", serial, key);
			};
			for (const ryml::ConstNodeRef& h : cnode["codeHooks"].children())
			{
				if (!h.is_map())
					continue;
				const std::optional<u32> hook = h.has_child("hookAddress") ? parseAddress(nodeVal(h["hookAddress"])) : std::nullopt;
				const std::optional<u32> cave = h.has_child("caveAddress") ? parseAddress(nodeVal(h["caveAddress"])) : std::nullopt;
				const std::optional<u32> scr = h.has_child("scratchAddress") ? parseAddress(nodeVal(h["scratchAddress"])) : std::nullopt;
				const std::optional<u32> tail = h.has_child("tailJump") ? parseAddress(nodeVal(h["tailJump"])) : std::nullopt;
				if (!hook.has_value() || !cave.has_value() || !scr.has_value() || !tail.has_value())
				{
					Console.WarningFmt("(VR) ProfileDB: Serial '{}' codeHook needs hookAddress/caveAddress/scratchAddress/tailJump; skipping it.", serial);
					continue;
				}
				CameraCodeHook ch;
				ch.hook_address = hook.value();
				ch.cave_address = cave.value();
				ch.scratch_address = scr.value();
				ch.tail_jump_address = tail.value();
				if (h.has_child("enabled"))
					ch.enabled = StringUtil::compareNoCase(nodeVal(h["enabled"]), "true");
				if (h.has_child("source"))
				{
					const std::optional<CameraSource> s = parseCameraSource(nodeVal(h["source"]));
					if (s.has_value())
						ch.source = s.value();
				}
				readOptionalFloat(serial, h, "scale", "codeHook scale", ch.scale);
				readOptionalFloat(serial, h, "axisSign", "codeHook axisSign", ch.axis_sign);
				readReg(h, "targetFpr", ch.target_fpr);
				readReg(h, "scratchFpr", ch.scratch_fpr);
				readReg(h, "addrGpr", ch.addr_gpr);
				cam.code_hooks.push_back(ch);
			}
		}

		// PSXR: padLook (head yaw sent as the right stick) is not ported.
		if (cnode.has_child("padLook"))
			cam.not_ported.emplace_back("padLook");
		if (cnode.has_child("directLook"))
		{
			CameraDirectLook dl;
			std::string why = parseDirectLook(serial, cnode["directLook"], dl);
			// PSXR: the headset shows the picture at the lens it was drawn with, so that has to be known.
			if (why.empty() && (!cam.lens.has_value() || !cam.lens->invtan_address))
				why = "the profile has no camera.lens with `model: invtan`, which showing its picture needs";
			if (why.empty())
				cam.direct_look = std::move(dl);
			else
			{
				cam.not_ported.emplace_back("directLook");
				Console.WriteLnFmt("(VR) ProfileDB: Serial '{}' camera.directLook is not used: {}.", serial, why);
			}
		}

		// PSXR: `driver: name`: the game has code of its own here (GameDriver.h).
		if (cnode.has_child("driver"))
			cam.driver = std::string(nodeVal(cnode["driver"]));

		if (cnode.has_child("requiresWorldProjection"))
		{
			const std::string_view v = nodeVal(cnode["requiresWorldProjection"]);
			if (StringUtil::compareNoCase(v, "true"))
				cam.requires_world_projection = true;
			else if (!StringUtil::compareNoCase(v, "false"))
			{
				Console.WarningFmt("(VR) ProfileDB: Serial '{}' camera block DROPPED: requiresWorldProjection must be true or "
								   "false, not '{}'.", serial, v);
				return std::nullopt;
			}
		}

		if (cam.writes.empty() && cam.matrix_writes.empty() && cam.head_basis.empty() &&
			cam.code_hooks.empty() && !cam.direct_look.has_value() &&
			cam.driver.empty() && cam.not_ported.empty())
		{
			Console.WarningFmt("(VR) ProfileDB: Serial '{}' has a camera block with no usable ops; ignoring it.", serial);
			return std::nullopt;
		}

		return cam;
	}

	// PSXR: one file, one serial (PenguinScreen2's variant lists are not ported).
	void loadFile(const std::string& path, const char* tier)
	{
		std::optional<std::string> text = FileSystem::ReadFileToString(path.c_str());
		if (!text.has_value())
			return;
		Error error;
		std::optional<ryml::Tree> tree = ParseYAMLFromString(ryml::to_csubstr(text.value()), ryml::to_csubstr(path), &error);
		if (!tree.has_value())
		{
			Console.WarningFmt("(VR) ProfileDB: {} is not valid YAML: {}", path, error.GetDescription());
			return;
		}
		const ryml::ConstNodeRef root = tree->crootref();
		if (!root.is_map())
			return;
		for (const ryml::ConstNodeRef& node : root.children())
		{
			if (!node.has_key())
				continue;
			const std::string serial(node.key().data(), node.key().size());
			if (!node.is_map())
			{
				Console.WarningFmt("(VR) ProfileDB: {} '{}' is not a single profile (variant lists are not in PSXR); skipping it.", path, serial);
				continue;
			}
			VR::ProfileDB::Profile p;
			p.serial = StringUtil::toUpper(serial);
			p.source_path = path;
			if (node.has_child("name"))
				p.name = std::string(nodeVal(node["name"]));
			if (node.has_child("crcs") && node["crcs"].is_seq())
			{
				for (const ryml::ConstNodeRef& c : node["crcs"].children())
				{
					if (const std::optional<u32> crc = parseHexU32(nodeVal(c)); crc.has_value())
						p.crcs.push_back(crc.value());
				}
			}
			if (node.has_child("camera") && node["camera"].is_map())
				p.camera = parseCamera(p.serial, node["camera"]);
			if (p.camera.has_value() && (p.camera->direct_look.has_value() || p.camera->follow.has_value()) && node.has_child("fov"))
				p.camera->lens_lever = parseLensLever(p.serial, node["fov"]);
			std::string key = StringUtil::toLower(serial);
			if (s_profiles.count(key))
				Console.WriteLnFmt("(VR) ProfileDB: {} profile {} overrides the earlier one ({})", tier, p.serial, path);
			s_profiles[std::move(key)] = std::move(p);
		}
	}

	void loadFolder(const std::string& dir, const char* tier)
	{
		if (dir.empty() || !FileSystem::DirectoryExists(dir.c_str()))
			return;
		FileSystem::FindResultsArray files;
		FileSystem::FindFiles(dir.c_str(), "*.yaml", FILESYSTEM_FIND_FILES, &files);
		std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.FileName < b.FileName; });
		for (const FILESYSTEM_FIND_DATA& fd : files)
			loadFile(fd.FileName, tier);
	}
} // namespace

void VR::ProfileDB::EnsureLoaded()
{
	std::lock_guard lock(s_mutex);
	if (s_loaded)
		return;
	s_loaded = true;
	s_profiles.clear();
	loadFolder(Path::Combine(EmuFolders::Resources, "vr-profiles"), "shipped");
	loadFolder(Path::Combine(EmuFolders::DataRoot, "vr-profiles"), "user");
	if (const char* dev = std::getenv("PSXR_VR_PROFILES_DIR"))
		loadFolder(dev, "dev");
	Console.WriteLnFmt("(VR) ProfileDB: {} profile(s) loaded", s_profiles.size());
}

void VR::ProfileDB::Reset()
{
	std::lock_guard lock(s_mutex);
	s_loaded = false;
	s_profiles.clear();
}

const VR::ProfileDB::Profile* VR::ProfileDB::Lookup(const std::string_view serial, u32 crc)
{
	EnsureLoaded();
	std::lock_guard lock(s_mutex);
	const auto it = s_profiles.find(StringUtil::toLower(serial));
	if (it == s_profiles.end())
		return nullptr;
	const Profile& p = it->second;
	if (!p.crcs.empty() && std::find(p.crcs.begin(), p.crcs.end(), crc) == p.crcs.end())
		return nullptr;
	return &p;
}
