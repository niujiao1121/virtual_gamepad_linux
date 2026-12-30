#include "ui/controller_ui.h"
#include "ui/settings_panel.h"
#include <SDL.h>
#include <imgui.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool ok, const char* why) {
  if (!ok) throw std::runtime_error(why);
}

// 使用实际 ImGui 按钮、配置目录和 UDP 套接字，不创建设备或依赖桌面。
void Test(const std::filesystem::path& root) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);
  Check(fd >= 0, "socket");
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof(addr);
  Check(!bind(fd, reinterpret_cast<sockaddr*>(&addr), len), "bind");
  Check(!getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len), "name");
  SettingsPanel fresh(root / "fresh");
  auto profile = fresh.active();
  Check(profile.virtual_output && !profile.network_output && profile.bindings.size() == 2 &&
        profile.pattern == "{lx:.3f} {ly:.3f}", "unexpected initial profile");
  Binding button;
  button.source = "A";
  button.target = "pressed";
  button.action = "set";
  profile.bindings.push_back(button);
  profile.pattern = "TEST {pressed:d}";
  profile.network_output = true;
  profile.virtual_output = false;
  profile.port = ntohs(addr.sin_port);
  profile.Save(root / "virtual_gamepad_linux/active.toml");

  VirtualGamepadDevice device;
  ControllerUi ui;
  Check(!ui.virtual_enabled() && !ui.settings_open(), "initial output flags");
  auto& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = {880,580};
  io.DeltaTime = 1.f / 60;
  unsigned char* pixels;
  int w,h;
  io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
  GamepadState state;
  auto frame = [&](int x, int y, bool down = false) {
    io.AddMousePosEvent(x,y);
    io.AddMouseButtonEvent(0,down);
    ImGui::NewFrame();
    ui.Draw(&state, &device);
    ImGui::Render();
  };
  // 菜单关闭时检查 SYSTEM 下方的中央留白，确认竖屏只随网络开关显示或隐藏。
  auto screen_visible = [] {
    const auto* data = ImGui::GetDrawData();
    for (int i = 0; i < data->CmdListsCount; ++i) {
      for (const auto& vertex : data->CmdLists[i]->VtxBuffer) {
        const auto pos = vertex.pos;
        if (pos.x > 350 && pos.x < 530 && pos.y > 230 && pos.y < 520) return true;
      }
    }
    return false;
  };
  auto click = [&](int x, int y) {
    frame(x,y);
    frame(x,y,true);
    frame(x,y,false);
    frame(x,y);
  };
  auto read = [&] {
    char buf[256];
    auto n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
    return n < 0 ? std::string{} : std::string(buf, n);
  };
  frame(0,0);
  Check(screen_visible(), "missing network screen in standby");
  // 摇杆名称与按压键整体居中后，按压键不应触发轴移动。
  frame(230,353,true);
  Check(state.ls && state.lx == 0 && state.ly == 0, "LS hit area");
  frame(230,353,false);
  frame(733,526,true);
  Check(state.rs && state.rx == 0 && state.ry == 0, "RS hit area");
  frame(733,526,false);
  frame(690,250,true);
  Check(state.y && !state.x && !state.b && !state.a, "Y hit area");
  frame(690,250,false);
  frame(190,421,true);
  Check(state.dpad_up && !state.dpad_down, "D-pad hit area");
  frame(190,421,false);
  ui.ToggleSettings(&state);
  frame(0,0);
  frame(0,0);
  Check(read().empty(), "standby sent data");
  click(710,517);
  Check(!ui.settings_open(), "start did not close menu");
  Check(screen_visible(), "missing network screen during transmission");
  click(690,314); // A
  Check(!state.a, "button did not release");
  bool received = false;
  for (int i = 0; i < 100 && !received; ++i) {
    SDL_Delay(5);
    received = read() == "TEST 1";
  }
  Check(received, "did not receive mapped A");
  ui.ToggleSettings(&state);
  frame(0,0);
  frame(0,0);
  click(710,517); // Stop
  Check(ui.settings_open(), "stop should leave menu open");
  while (!read().empty()) {}
  SDL_Delay(80);
  Check(read().empty(), "stop did not stop");
  ui.ToggleSettings(&state);
  frame(0,0);
  Check(screen_visible(), "missing network screen after stop");
  auto check_screen = [&](ControllerUi& panel, bool expected, const char* message) {
    ImGui::NewFrame();
    panel.Draw(&state, &device);
    ImGui::Render();
    Check(screen_visible() == expected, message);
  };
  ControllerUi reopened;
  check_screen(reopened, true, "missing standby screen on restart");
  profile.network_output = false;
  profile.Save(root / "virtual_gamepad_linux/active.toml");
  ControllerUi disabled;
  check_screen(disabled, false, "network screen visible with network disabled");
  ControllerUi network_only(true);
  check_screen(network_only, true, "missing standby screen in network-only mode");
  profile.network_output = true;
  profile.Save(root / "virtual_gamepad_linux/active.toml");
  SDL_Delay(80);
  Check(!reopened.virtual_enabled() && read().empty(), "settings or standby lost on restart");
  close(fd);

  // 同一帧内连续按下和释放不得丢档。用 SDL 虚拟窗口验证应用后的尺寸。
  setenv("SDL_VIDEODRIVER", "dummy", 1);
  Check(SDL_Init(SDL_INIT_VIDEO) == 0, "SDL dummy video");
  auto* window = SDL_CreateWindow("zoom", 0, 0, 880, 580, SDL_WINDOW_HIDDEN);
  Check(window != nullptr, "zoom test window");
  auto zoom = [&](int offset, int count, int expected) {
    SDL_Event e{};
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = ui.window_width() - offset;
    e.button.y = ui.window_height() - 18;
    for (int i = 0; i < count; ++i) {
      e.type = SDL_MOUSEBUTTONDOWN;
      Check(ui.HandleZoomEvent(e), "missed zoom press");
      e.type = SDL_MOUSEBUTTONUP;
      Check(ui.HandleZoomEvent(e), "missed zoom release");
    }
    Check(ui.PrepareZoom(), "no pending zoom");
    Check(ui.window_width() == expected * 44, "wrong preview scale");
    Check(ui.UpdateWindow(window), "resize failed");
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    Check(w == expected * 44 && h == expected * 29 && w == ui.window_width() &&
          h == ui.window_height(), "zoom click count or frame size mismatch");
  };
  zoom(36, 1, 21);
  zoom(132, 6, 15);
  zoom(36, 5, 20);
  SDL_DestroyWindow(window);
  SDL_Quit();

  // 居中提示的左边缘到中轴的距离应随每个缩放档递增。
  float previous = 0;
  for (int percent = 50; percent <= 130; percent += 5) {
    std::ofstream(root / "virtual_gamepad_linux/settings.conf") << "scale " << percent / 100.f << "\n";
    ControllerUi scaled;
    io.DisplaySize = {float(scaled.window_width()), float(scaled.window_height())};
    ImGui::NewFrame();
    scaled.Draw(&state, &device);
    ImGui::Render();
    const auto* data = ImGui::GetDrawData();
    // 纯网络模式下也应保留右上角设备 ID。
    bool has_device_id = false;
    float extent = 0;
    for (int i = 0; i < data->CmdListsCount; ++i) {
      for (const auto& vertex : data->CmdLists[i]->VtxBuffer) {
        if (vertex.pos.y < io.DisplaySize.y * 0.073f &&
            vertex.pos.x > io.DisplaySize.x * 0.90f &&
            vertex.col == IM_COL32(0x9A,0xA3,0xB2,0xFF)) has_device_id = true;
        const float dx = io.DisplaySize.x / 2 - vertex.pos.x;
        if (vertex.pos.y > io.DisplaySize.y - 29 && dx > extent && dx < 82 &&
            vertex.col == IM_COL32(0x6F,0xE3,0xC2,0xFF)) extent = dx;
      }
    }
    Check(has_device_id, "missing device ID in network-only mode");
    Check(extent > previous, "F8 hint did not scale with panel");
    previous = extent;
  }
}
}  // namespace

int main() {
  char dir[] = "/tmp/vgp-panel-XXXXXX";
  if (!mkdtemp(dir)) return 1;
  setenv("XDG_CONFIG_HOME", dir, 1);
  ImGui::CreateContext();
  ControllerUi::InitFonts();
  int result = 0;
  try { Test(dir); }
  catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  ImGui::DestroyContext();
  std::filesystem::remove_all(dir);
  return result;
}
