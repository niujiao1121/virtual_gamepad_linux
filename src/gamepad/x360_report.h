#pragma once

#include "gamepad/virtual_gamepad.h"
#include <algorithm>
#include <array>
#include <cmath>

// UI 与 Xbox 360 都以上推为正，负端点比正端点多一个取值。
template <typename Report>
Report MakeReport(const GamepadState& s) {
  auto axis = [](float x) {
    return std::lround(std::clamp(x, -1.f, 1.f) * (x < 0 ? 32768 : 32767));
  };
  auto trigger = [](float x) {
    return std::lround(std::clamp(x, 0.f, 1.f) * 255);
  };
  Report r{};
  r.sThumbLX = axis(s.lx);
  r.sThumbLY = axis(s.ly);
  r.sThumbRX = axis(s.rx);
  r.sThumbRY = axis(s.ry);
  r.bLeftTrigger = trigger(s.lt);
  r.bRightTrigger = trigger(s.rt);
  // 按 XUSB_REPORT 位序排列，第 11 位保留。
  const bool buttons[] = {s.dpad_up, s.dpad_down, s.dpad_left, s.dpad_right,
                          s.start, s.back, s.ls, s.rs, s.lb, s.rb, s.guide, false,
                          s.a, s.b, s.x, s.y};
  for (int i = 0; i < 16; ++i)
    if (buttons[i]) r.wButtons |= 1u << i;
  return r;
}

// VIIPER 的 TCP 输入帧使用小端 32 位按键掩码，末尾保留 6 字节。
inline std::array<std::uint8_t, 20> MakeViiperFrame(const GamepadState& state) {
  struct Report {
    std::uint16_t wButtons;
    std::uint8_t bLeftTrigger, bRightTrigger;
    std::int16_t sThumbLX, sThumbLY, sThumbRX, sThumbRY;
  };
  const auto r = MakeReport<Report>(state);
  std::array<std::uint8_t, 20> frame{};
  auto put = [&](int i, std::uint16_t value) {
    frame[i] = value & 0xff;
    frame[i + 1] = value >> 8;
  };
  put(0, r.wButtons);
  frame[4] = r.bLeftTrigger;
  frame[5] = r.bRightTrigger;
  put(6, r.sThumbLX);
  put(8, r.sThumbLY);
  put(10, r.sThumbRX);
  put(12, r.sThumbRY);
  return frame;
}
