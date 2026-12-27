// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

// An ordinary gamepad paired with the headset (an Xbox controller over Bluetooth). On Android the
// activity gets its events and hands them over with SetGamepad; the shell reads them once per
// frame and adds them to what the headset's own controllers send the game.
//
// A Cross, B Circle, X Square, Y Triangle, bumpers L1 and R1, triggers L2 and R2, stick clicks L3
// and R3, Menu Start. View is Select when tapped, and opens PSXR's menu when held for a second.
namespace PSXR::VR::Input
{
struct GamepadState
{
  bool connected = false;
  uint32_t buttons = 0;  // 1 << RETRO_DEVICE_ID_JOYPAD_*
  float left_x = 0.0f;   // -1 to 1, right and down positive
  float left_y = 0.0f;
  float right_x = 0.0f;
  float right_y = 0.0f;
  float left_trigger = 0.0f;  // 0 to 1
  float right_trigger = 0.0f;
};

// Any thread.
void SetGamepad(const GamepadState& state);
GamepadState GetGamepad();

class GamepadFilter
{
public:
  static constexpr int64_t MENU_HOLD_NS = 1'000'000'000;
  static constexpr int64_t PULSE_NS = 100'000'000;
  static constexpr float DEAD_ZONE = 0.05f; // enough for a resting stick; more swallows small steering
  static constexpr float TRIGGER_ON = 0.35f;
  static constexpr float TRIGGER_OFF = 0.20f;

  struct Output
  {
    uint32_t joypad = 0;
    int16_t left_x = 0;
    int16_t left_y = 0;
    int16_t right_x = 0;
    int16_t right_y = 0;
    bool open_menu = false;  // for the one frame View has been held long enough in
  };

  // `blocked`: PSXR's menu has the pad. The game gets nothing, and a button that is down when the
  // menu closes stays away from the game until it is let go.
  Output Update(const GamepadState& state, int64_t now_ns, bool blocked);
  // Nothing held counts any more (the session lost focus).
  void Reset();

private:
  uint32_t m_ignored = 0;
  bool m_lt = false;
  bool m_rt = false;
  bool m_view_down = false;
  bool m_view_used = false;
  int64_t m_view_since = 0;
  int64_t m_select_until = 0;
};

// The game's pad gets both: every button of either, and for each stick the one pushed further.
void AddStick(int16_t* x, int16_t* y, int16_t pad_x, int16_t pad_y);
}  // namespace PSXR::VR::Input
