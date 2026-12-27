// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vr/input/gamepad.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "libretro.h"

namespace PSXR::VR::Input
{
namespace
{
std::mutex s_mutex;
GamepadState s_state;

constexpr uint32_t Joypad(unsigned id)
{
  return 1u << id;
}

// Round dead zone; past it the stick starts from 0 and still reaches the edge.
void Stick(float x, float y, int16_t* out_x, int16_t* out_y)
{
  const float length = std::hypot(x, y);
  if (!std::isfinite(length) || length <= GamepadFilter::DEAD_ZONE)
  {
    *out_x = *out_y = 0;
    return;
  }
  const float scale = (length - GamepadFilter::DEAD_ZONE) / (1.0f - GamepadFilter::DEAD_ZONE) / length;
  const auto axis = [scale](float v) {
    return static_cast<int16_t>(std::lround(std::clamp(v * scale, -1.0f, 1.0f) * 32767.0f));
  };
  *out_x = axis(x);
  *out_y = axis(y);
}
}  // namespace

void SetGamepad(const GamepadState& state)
{
  std::scoped_lock lock{s_mutex};
  s_state = state;
}

GamepadState GetGamepad()
{
  std::scoped_lock lock{s_mutex};
  return s_state;
}

GamepadFilter::Output GamepadFilter::Update(const GamepadState& state, int64_t now_ns, bool blocked)
{
  constexpr uint32_t kView = Joypad(RETRO_DEVICE_ID_JOYPAD_SELECT);
  Output out;
  if (!state.connected)
  {
    Reset();
    return out;
  }

  m_lt = state.left_trigger > (m_lt ? TRIGGER_OFF : TRIGGER_ON);
  m_rt = state.right_trigger > (m_rt ? TRIGGER_OFF : TRIGGER_ON);
  uint32_t down = state.buttons;
  down |= m_lt ? Joypad(RETRO_DEVICE_ID_JOYPAD_L2) : 0u;
  down |= m_rt ? Joypad(RETRO_DEVICE_ID_JOYPAD_R2) : 0u;

  if (blocked)
  {
    m_ignored = down;
    m_view_down = false;
    m_select_until = 0;
    return out;
  }
  m_ignored &= down;
  down &= ~m_ignored;

  if (down & kView)
  {
    if (!m_view_down)
    {
      m_view_down = true;
      m_view_used = false;
      m_view_since = now_ns;
    }
    else if (!m_view_used && now_ns - m_view_since >= MENU_HOLD_NS)
    {
      m_view_used = true;
      out.open_menu = true;
    }
  }
  else if (m_view_down)
  {
    m_view_down = false;
    if (!m_view_used)
      m_select_until = now_ns + PULSE_NS;
  }

  out.joypad = down & ~kView;
  if (now_ns < m_select_until)
    out.joypad |= kView;
  Stick(state.left_x, state.left_y, &out.left_x, &out.left_y);
  Stick(state.right_x, state.right_y, &out.right_x, &out.right_y);
  return out;
}

void GamepadFilter::Reset()
{
  *this = GamepadFilter{};
  // What is still held when the pad counts again must be let go first.
  m_ignored = ~0u;
}

void AddStick(int16_t* x, int16_t* y, int16_t pad_x, int16_t pad_y)
{
  const auto square = [](int v) { return static_cast<int64_t>(v) * v; };
  if (square(pad_x) + square(pad_y) > square(*x) + square(*y))
  {
    *x = pad_x;
    *y = pad_y;
  }
}
}  // namespace PSXR::VR::Input
