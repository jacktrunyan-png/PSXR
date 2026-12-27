// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0

#include "VR/GameDriverHost.h"
#include "VR/ExecHook.h"

#include "Config.h"
#include "Host.h"
#include "Memory.h"
#include "R5900.h"

#include "common/Console.h"
#include "common/StringUtil.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <vector>

#ifndef _WIN32
#include <dlfcn.h>
#endif

namespace VR::GameDriver
{
	namespace Detail
	{
		Hook s_hooks[kHooks] = {};
		std::atomic<int> s_count{0};
		u32 s_jump = 0;
	}

	namespace
	{
		struct Word
		{
			u32 address;
			u32 was;
			u32 now;
		};

		const Game* s_game = nullptr; // armed
		const Game* s_refused = nullptr;
		// A game is asked again after a refusal: it may still have been coming in from the disc.
		constexpr int kAskAgainVsyncs = 15;
		int s_asked_ago = 0;
		bool s_quiet = false; // the refusal has been said
		std::vector<Word> s_words;
		Drawn s_drawn;
		Hud s_hud = Hud::Usual;

		std::mutex s_mutex; // the input and the shakes
		Input s_input;
		float s_buzz[2][2] = {};
		std::atomic<const Game*> s_pad_game{nullptr};
		std::mutex s_pad_mutex; // a driver isn't taken out under Game::pad

		bool InRam(u32 a)
		{
			return a >= 0x00010000u && (a & 3) == 0 && a <= Ps2MemSize::MainRam - 4;
		}

		void WriteWord(u32 address, u32 word)
		{
			memWrite32(address, word);
			Cpu->Clear(address, 1);
		}

		bool HostHook(u32 pc, u32 expect, int id)
		{
			const auto refuse = [pc](const char* why) {
				if (!s_quiet)
					Console.WarningFmt("(VR) driver: no hook at {:#010x}: {}.", pc, why);
				return false;
			};
			const int n = Detail::s_count.load(std::memory_order_relaxed);
			if (n >= Detail::kHooks)
				return refuse("too many");
			if (!InRam(pc) || !InRam(pc - 4))
				return refuse("not in main RAM");
			if (memRead32(pc) != expect)
				return refuse("the game holds another instruction there");
			if (ExecHook::HasDelaySlot(memRead32(pc - 4)))
				return refuse("it is a delay slot");
			for (int i = 0; i < n; i++)
			{
				if (Detail::s_hooks[i].pc == pc)
					return refuse("there is one already");
			}
			Detail::s_hooks[n] = {pc, expect, id};
			Detail::s_count.store(n + 1, std::memory_order_release);
			Cpu->Clear(pc, 1);
			return true;
		}

		bool HostCode(u32 address, u32 expect, u32 word)
		{
			if (!InRam(address))
				return false;
			const u32 now = memRead32(address);
			// A state saved with the driver in has its words already.
			if (now != expect && now != word)
			{
				if (!s_quiet)
					Console.WarningFmt("(VR) driver: {:#010x} holds {:#010x}, not {:#010x}; left alone.", address, now, expect);
				return false;
			}
			for (Word& w : s_words)
			{
				if (w.address != address)
					continue;
				w.now = word;
				WriteWord(address, word);
				return true;
			}
			s_words.push_back({address, expect, word});
			WriteWord(address, word);
			return true;
		}

		void HostLog(const char* text)
		{
			Console.WriteLnFmt("(VR) driver: {}", text);
		}

		double HostSetting(const char* key, double fallback)
		{
			const Game* g = s_game ? s_game : s_refused;
			if (!g)
				return fallback;
			return ::Host::GetDoubleSettingValue(g->name, key, fallback);
		}

		void HostDrew(u32 serial, float tan_h, float tan_v)
		{
			s_drawn = {s_drawn.count + 1, serial, tan_h, tan_v};
		}

		void HostHud(Hud rule)
		{
			s_hud = rule;
		}

		void HostBuzz(int hand, float strength, float seconds)
		{
			if (hand < 0 || hand > 1 || !std::isfinite(strength) || !std::isfinite(seconds))
				return;
			std::lock_guard lock(s_mutex);
			s_buzz[hand][0] = std::max(s_buzz[hand][0], std::clamp(strength, 0.0f, 1.0f));
			s_buzz[hand][1] = std::max(s_buzz[hand][1], std::clamp(seconds, 0.0f, 1.0f));
		}

		Host s_host;

		const Game* Loaded()
		{
			static const Game* s_loaded = []() -> const Game* {
				const char* path = std::getenv("PSXR_GAME_DRIVER"); // development only
				if (!path || !*path)
					return nullptr;
#ifndef _WIN32
				void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
				const Entry entry = lib ? reinterpret_cast<Entry>(dlsym(lib, kEntryName)) : nullptr;
				const Game* g = entry ? entry() : nullptr;
				if (!g || g->version != kVersion)
				{
					const char* why = lib ? "it has no driver for this build" : dlerror();
					Console.ErrorFmt("(VR) driver: {} is not used: {}", path, why ? why : "?");
					return nullptr;
				}
				Console.WriteLnFmt("(VR) driver: {} from {}", g->name, path);
				return g;
#else
				return nullptr;
#endif
			}();
			return s_loaded;
		}

		const Game* Find(const std::string& name)
		{
			if (const Game* g = Loaded(); g && name == g->name)
				return g;
			for (const Game* g : {Games::ViceCity()})
			{
				if (g && name == g->name)
					return g;
			}
			return nullptr;
		}

		void DropHooks()
		{
			const int n = Detail::s_count.exchange(0, std::memory_order_acq_rel);
			for (int i = 0; i < n; i++)
				Cpu->Clear(Detail::s_hooks[i].pc, 1);
		}
	}

	bool Known(const std::string& name)
	{
		return Find(name) != nullptr;
	}

	void SetInput(const Input& in)
	{
		std::lock_guard lock(s_mutex);
		s_input = in;
	}

	void FilterPad(Pad& pad)
	{
		std::lock_guard pad_lock(s_pad_mutex);
		const Game* g = s_pad_game.load(std::memory_order_acquire);
		if (!g || !g->pad)
			return;
		Input in;
		{
			std::lock_guard lock(s_mutex);
			in = s_input;
		}
		g->pad(pad, in);
	}

	bool TakeBuzz(int hand, float* strength, float* seconds)
	{
		std::lock_guard lock(s_mutex);
		if (s_buzz[hand][0] <= 0.0f)
			return false;
		*strength = s_buzz[hand][0];
		*seconds = s_buzz[hand][1];
		s_buzz[hand][0] = s_buzz[hand][1] = 0.0f;
		return true;
	}

	bool Service(const std::string& name, const Input& head, bool state_loaded)
	{
		const Game* g = Find(name);
		if (s_game && (s_game != g || state_loaded))
			Release(s_game == g); // a loaded state holds this driver's words, or the game's own: both are known
		if (!g || !ExecHook::Supported())
			return false;
		if (!s_game)
		{
			if (g == s_refused && !state_loaded && ++s_asked_ago < kAskAgainVsyncs)
				return false;
			s_asked_ago = 0;
			s_quiet = g == s_refused;
			s_refused = g;
			s_host = Host{kVersion, eeMem->Main, Ps2MemSize::ExposedRam, HostHook, HostCode, HostLog, HostSetting, HostDrew, HostHud,
				HostBuzz};
			s_drawn = {};
			s_hud = Hud::Usual;
			if (!g->arm(&s_host))
			{
				DropHooks();
				for (const Word& w : s_words)
					WriteWord(w.address, w.was);
				s_words.clear();
				if (!s_quiet)
					Console.WarningFmt("(VR) driver: {} did not take the game yet.", g->name);
				return false;
			}
			s_refused = nullptr;
			s_game = g;
			s_pad_game.store(g, std::memory_order_release);
			Console.WriteLnFmt("(VR) driver: {} is in: {} hooks, {} words.", g->name, Detail::s_count.load(), s_words.size());
		}
		Input in;
		{
			std::lock_guard lock(s_mutex);
			in = s_input;
		}
		in.serial = head.serial;
		in.head_valid = head.head_valid;
		in.view_tan = head.view_tan;
		std::copy(std::begin(head.head_pos), std::end(head.head_pos), in.head_pos);
		std::copy(std::begin(head.head_quat), std::end(head.head_quat), in.head_quat);
		g->vsync(in);
		return true;
	}

	void Release(bool restore)
	{
		s_refused = nullptr;
		if (!s_game)
			return;
		{
			std::lock_guard pad_lock(s_pad_mutex);
			s_pad_game.store(nullptr, std::memory_order_release);
		}
		DropHooks();
		if (restore)
		{
			for (const Word& w : s_words)
			{
				if (memRead32(w.address) == w.now)
					WriteWord(w.address, w.was);
			}
		}
		s_words.clear();
		if (s_game->disarm)
			s_game->disarm();
		Console.WriteLnFmt("(VR) driver: {} is out.", s_game->name);
		s_game = nullptr;
		s_drawn = {};
		s_hud = Hud::Usual;
	}

	const Drawn& LastDrawn()
	{
		return s_drawn;
	}

	u32 FrameAge(const std::string& name)
	{
		const Game* g = Find(name);
		return g ? g->frame_age : 0;
	}

	Hud HudRule()
	{
		return s_hud;
	}

	void OnHit(u32 pc)
	{
		Detail::s_jump = 0;
		const Game* g = s_game;
		if (!g)
			return; // compiled code may outlive a release until its next dispatch
		const u32 at = pc & 0x1FFFFFFFu;
		const int n = Detail::s_count.load(std::memory_order_relaxed);
		for (int i = 0; i < n; i++)
		{
			if (Detail::s_hooks[i].pc != at)
				continue;
			Regs r;
			r.gpr = &cpuRegs.GPR.r[0].UD[0];
			r.fpr = &fpuRegs.fpr[0];
			r.read_f = [](const void* fpr, int f) { return std::bit_cast<float>(static_cast<const FPRreg*>(fpr)[f].Word()); };
			r.write_f = [](void* fpr, int f, float v) { static_cast<FPRreg*>(fpr)[f].SetWord(std::bit_cast<u32>(v)); };
			r.pc = at;
			g->hit(Detail::s_hooks[i].id, r);
			cpuRegs.GPR.r[0].UD[0] = cpuRegs.GPR.r[0].UD[1] = 0;
			if (r.jump && r.jump != at)
			{
				cpuRegs.pc = r.jump;
				Detail::s_jump = 1;
			}
			return;
		}
	}
}
