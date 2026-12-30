#include "gamepad/x360_report.h"

// 在没有 Windows 驱动的 Linux 构建机上检查每个输入字段。
struct TestReport {
  std::uint16_t wButtons;
  std::uint8_t bLeftTrigger, bRightTrigger;
  std::int16_t sThumbLX, sThumbLY, sThumbRX, sThumbRY;
};

int main() {
  using S = GamepadState;
  const auto idle = MakeReport<TestReport>({});
  if (idle.wButtons || idle.bLeftTrigger || idle.bRightTrigger ||
      idle.sThumbLX || idle.sThumbLY || idle.sThumbRX || idle.sThumbRY) return 1;

  struct Binding { bool S::*key; unsigned mask; };
  for (auto binding : {Binding{&S::a, 0x1000}, {&S::b, 0x2000}, {&S::x, 0x4000},
                       {&S::y, 0x8000}, {&S::guide, 0x400}, {&S::lb, 0x100},
                       {&S::rb, 0x200}, {&S::start, 16}, {&S::back, 32},
                       {&S::ls, 64}, {&S::rs, 128}, {&S::dpad_left, 4},
                       {&S::dpad_right, 8}, {&S::dpad_up, 1}, {&S::dpad_down, 2}}) {
    S s;
    s.*binding.key = true;
    if (MakeReport<TestReport>(s).wButtons != binding.mask) return 2;
  }

  S s;
  s.lx = -1; s.ly = 1; s.rx = 0.5f; s.ry = -0.5f;
  s.lt = 0.5f; s.rt = 1;
  s.a = s.lb = true;
  const auto r = MakeReport<TestReport>(s);
  if (r.sThumbLX != -32768 || r.sThumbLY != 32767 || r.sThumbRX != 16384 ||
      r.sThumbRY != -16384 || r.bLeftTrigger != 128 || r.bRightTrigger != 255 ||
      r.wButtons != 0x1100) return 3;
  const std::array<std::uint8_t, 20> expected{0, 0x11, 0, 0, 128, 255, 0, 128,
      255, 127, 0, 64, 0, 192, 0, 0, 0, 0, 0, 0};
  if (MakeViiperFrame(s) != expected || MakeViiperFrame({}) != decltype(expected){}) return 5;
  s.lx = 2; s.ly = -2; s.lt = -1; s.rt = 2;
  const auto limit = MakeReport<TestReport>(s);
  if (limit.sThumbLX != 32767 || limit.sThumbLY != -32768 ||
      limit.bLeftTrigger != 0 || limit.bRightTrigger != 255) return 4;
}
