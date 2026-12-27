// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdio>

#include "libretro.h"
#include "vr/input/gamepad.h"

using namespace PSXR::VR::Input;

static int s_failed = 0;
#define CHECK(x) \
  do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); s_failed++; } } while (0)

int main()
{
  constexpr int64_t kMs = 1'000'000;
  constexpr uint32_t kCross = 1u << RETRO_DEVICE_ID_JOYPAD_B;
  constexpr uint32_t kSelect = 1u << RETRO_DEVICE_ID_JOYPAD_SELECT;
  constexpr uint32_t kL2 = 1u << RETRO_DEVICE_ID_JOYPAD_L2;
  constexpr uint32_t kR2 = 1u << RETRO_DEVICE_ID_JOYPAD_R2;

  { // No pad: nothing, whatever the state holds.
    GamepadFilter f;
    GamepadState s;
    s.buttons = kCross;
    s.left_x = 1.0f;
    const auto o = f.Update(s, 0, false);
    CHECK(o.joypad == 0 && o.left_x == 0 && !o.open_menu);
  }
  { // Buttons, triggers with a gap between on and off, sticks with a dead zone and full reach.
    GamepadFilter f;
    GamepadState s;
    s.connected = true;
    f.Update(s, 0, false);
    s.buttons = kCross;
    s.left_trigger = 0.30f;
    s.right_trigger = 1.0f;
    s.left_x = 0.04f;
    s.right_y = 1.0f;
    auto o = f.Update(s, 10 * kMs, false);
    CHECK(o.joypad == (kCross | kR2));
    CHECK(o.left_x == 0 && o.left_y == 0 && o.right_x == 0 && o.right_y == 32767);
    s.left_trigger = 0.5f;
    CHECK(f.Update(s, 20 * kMs, false).joypad & kL2);
    s.left_trigger = 0.30f;
    CHECK(f.Update(s, 30 * kMs, false).joypad & kL2);
    s.left_trigger = 0.1f;
    CHECK(!(f.Update(s, 40 * kMs, false).joypad & kL2));
    s.left_x = -1.0f;
    s.left_y = -1.0f;
    o = f.Update(s, 50 * kMs, false);
    CHECK(o.left_x < -20000 && o.left_x == o.left_y);
  }
  { // View tapped: a short Select. Held: the menu, once, and no Select.
    GamepadFilter f;
    GamepadState s;
    s.connected = true;
    f.Update(s, 0, false);
    s.buttons = kSelect;
    CHECK(f.Update(s, 10 * kMs, false).joypad == 0);
    s.buttons = 0;
    CHECK(f.Update(s, 100 * kMs, false).joypad == kSelect);
    CHECK(f.Update(s, 190 * kMs, false).joypad == kSelect);
    CHECK(f.Update(s, 210 * kMs, false).joypad == 0);
    s.buttons = kSelect;
    CHECK(!f.Update(s, 1000 * kMs, false).open_menu);
    CHECK(!f.Update(s, 1900 * kMs, false).open_menu);
    CHECK(f.Update(s, 2000 * kMs, false).open_menu);
    CHECK(!f.Update(s, 2010 * kMs, false).open_menu);
    s.buttons = 0;
    CHECK(f.Update(s, 2100 * kMs, false).joypad == 0);
  }
  { // The menu has the pad: nothing for the game, and what is still down when it closes waits.
    GamepadFilter f;
    GamepadState s;
    s.connected = true;
    f.Update(s, 0, false);
    s.buttons = kCross | kSelect;
    CHECK(f.Update(s, 10 * kMs, true).joypad == 0);
    CHECK(f.Update(s, 20 * kMs, false).joypad == 0);
    CHECK(!f.Update(s, 3000 * kMs, false).open_menu);
    s.buttons = 0;
    CHECK(f.Update(s, 3010 * kMs, false).joypad == 0);
    s.buttons = kCross;
    CHECK(f.Update(s, 3020 * kMs, false).joypad == kCross);
    f.Reset();
    CHECK(f.Update(s, 3030 * kMs, false).joypad == 0);
  }
  { // Two pads: the stick pushed further counts.
    int16_t x = 100, y = -200;
    AddStick(&x, &y, 0, 0);
    CHECK(x == 100 && y == -200);
    AddStick(&x, &y, -32767, 5);
    CHECK(x == -32767 && y == 5);
  }
  { // The hand-over.
    GamepadState s;
    s.connected = true;
    s.buttons = kCross;
    SetGamepad(s);
    CHECK(GetGamepad().connected && GetGamepad().buttons == kCross);
  }
  std::printf(s_failed ? "%d failed\n" : "all passed\n", s_failed);
  return s_failed ? 1 : 0;
}
