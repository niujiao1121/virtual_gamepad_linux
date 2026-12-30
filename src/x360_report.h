#pragma once

#include "virtual_gamepad.h"
#include <algorithm>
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
