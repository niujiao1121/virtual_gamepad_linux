#include "ui/controller_ui.h"
#ifdef VGP_ZOOM_TEST
#include "zoom.h"
#endif
#include "zoom/zoom_anchor.h"

#include "app/app_version.h"
#include "ui/settings_panel.h"
#include "gamepad/virtual_gamepad.h"

#include "imgui.h"

#include <SDL.h>
#ifdef _WIN32
#include <SDL_syswm.h>
#include "zoom/windows_resize.h"
#elif defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
#include <SDL_syswm.h>
#include <X11/Xutil.h>
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>

namespace {

// ---- 状态记忆 ------------------------------------------------------------

struct ButtonMemory { bool latched = false; };

struct StickMemory {
  bool locked = false;
  float lock_x = 0.0f, lock_y = 0.0f;
  float last_x = 0.0f, last_y = 0.0f;
};

struct UiMemory {
  bool hold_mode = false;
  ButtonMemory a, b, x, y, lb, rb, back, start, guide, ls, rs;
  ButtonMemory dpad_up, dpad_down, dpad_left, dpad_right;
  StickMemory left_stick, right_stick;
};

bool DigitalPressed(bool momentary, const ButtonMemory& m, bool hold_mode) {
  return momentary || (hold_mode && m.latched);
}

void ReleaseHeldInputs(UiMemory* ui, GamepadState* st) {
  ui->a.latched = false;
  ui->b.latched = false;
  ui->x.latched = false;
  ui->y.latched = false;
  ui->lb.latched = false;
  ui->rb.latched = false;
  ui->back.latched = false;
  ui->start.latched = false;
  ui->guide.latched = false;
  ui->ls.latched = false;
  ui->rs.latched = false;
  ui->dpad_up.latched = false;
  ui->dpad_down.latched = false;
  ui->dpad_left.latched = false;
  ui->dpad_right.latched = false;
  ui->left_stick.locked = false;
  ui->right_stick.locked = false;
  ui->left_stick.lock_x = 0.0f;
  ui->left_stick.lock_y = 0.0f;
  ui->right_stick.lock_x = 0.0f;
  ui->right_stick.lock_y = 0.0f;

  st->a = false;
  st->b = false;
  st->x = false;
  st->y = false;
  st->lb = false;
  st->rb = false;
  st->back = false;
  st->start = false;
  st->guide = false;
  st->ls = false;
  st->rs = false;
  st->dpad_up = false;
  st->dpad_down = false;
  st->dpad_left = false;
  st->dpad_right = false;
  st->lx = 0.0f;
  st->ly = 0.0f;
  st->rx = 0.0f;
  st->ry = 0.0f;
}

#ifndef _WIN32
// errno 数字 → 符号名，给状态屏的工程信息行用。
const char* ErrnoSymbol(int e) {
  switch (e) {
    case 0:       return "OK";
    case EPERM:   return "EPERM";
    case ENOENT:  return "ENOENT";
    case EINTR:   return "EINTR";
    case EIO:     return "EIO";
    case ENXIO:   return "ENXIO";
    case EBADF:   return "EBADF";
    case EAGAIN:  return "EAGAIN";
    case EACCES:  return "EACCES";
    case EBUSY:   return "EBUSY";
    case ENODEV:  return "ENODEV";
    case ENOTTY:  return "ENOTTY";
    case EPIPE:   return "EPIPE";
    case EINVAL:  return "EINVAL";
    case ENOSYS:  return "ENOSYS";
    default:      return "ERR";
  }
}

#endif

// ---- 配色（现代扁平 teal 强调）-----------------------------------------

constexpr ImU32 kPanel       = IM_COL32(0x16,0x1B,0x22,0xFF);
constexpr ImU32 kPanel2      = IM_COL32(0x1E,0x24,0x2E,0xFF);
constexpr ImU32 kPanelSink   = IM_COL32(0x10,0x14,0x1A,0xFF);
constexpr ImU32 kHairline    = IM_COL32(0x2A,0x31,0x40,0xFF);
constexpr ImU32 kHairlineDim = IM_COL32(0x22,0x29,0x35,0xFF);

constexpr ImU32 kTextPrimary = IM_COL32(0xE6,0xEA,0xF0,0xFF);
constexpr ImU32 kTextMute    = IM_COL32(0x9A,0xA3,0xB2,0xFF);
constexpr ImU32 kTextDim     = IM_COL32(0x6B,0x73,0x82,0xFF);
constexpr ImU32 kTextMicro   = IM_COL32(0x55,0x5C,0x6B,0xFF);
constexpr ImU32 kTextMono    = IM_COL32(0x6F,0xE3,0xC2,0xFF);

constexpr ImU32 kAccent      = IM_COL32(0x6F,0xE3,0xC2,0xFF);
constexpr ImU32 kAccentBd    = IM_COL32(0x8F,0xF0,0xD4,0xFF);
constexpr ImU32 kAccentSoft  = IM_COL32(0x6F,0xE3,0xC2,0x22);
constexpr ImU32 kAccentGlow  = IM_COL32(0x6F,0xE3,0xC2,0x55);

constexpr ImU32 kWarn        = IM_COL32(0xF2,0xB4,0x5A,0xFF);
constexpr ImU32 kError       = IM_COL32(0xFF,0x6E,0x6E,0xFF);
constexpr ImU32 kErrorSoft   = IM_COL32(0xFF,0x6E,0x6E,0x1A);

constexpr ImU32 kFaceY = IM_COL32(0xE8,0xC2,0x6B,0xFF);
constexpr ImU32 kFaceA = IM_COL32(0x5B,0xC0,0x89,0xFF);
constexpr ImU32 kFaceB = IM_COL32(0xE6,0x6B,0x6B,0xFF);
constexpr ImU32 kFaceX = IM_COL32(0x5C,0x8F,0xE8,0xFF);

// ---- 布局 ----------------------------------------------------------------

constexpr float kBaseW = 880.0f, kBaseH = 580.0f;
constexpr float kDefaultScale = 1.0f, kMinScale = 0.50f, kMaxScale = 1.30f, kScaleStep = 0.05f;
float g_ui_scale = kDefaultScale;
// 小窗口减缓字号缩小速度，避免最小比例下文字只有 6 像素。
constexpr int kDefaultStep = 10, kLastStep = 16;
std::array<ImFont*, kLastStep + 1> fonts{};
constexpr float FontPixels(int step) {
  return step <= kDefaultStep ? 10.f + 0.3f * step : 13.f * (1.f + (step - kDefaultStep) * kScaleStep);
}
// 固定缩放控件与客户区右下角的距离，避免连续点击时按钮跟着比例漂移。
constexpr float kZoomBottom = 7, kZoomHeight = 22, kZoomWidth = 32;
constexpr float kZoomLabel = 56, kZoomGap = 4, kZoomRight = 20;

float S(float v) { return v * g_ui_scale; }

#ifdef VGP_ZOOM_TEST
std::filesystem::path SettingsPath() { return zoom_test::Config(); }
#elif defined(_WIN32)
// SDL 返回 UTF-8 路径，转换后支持中文 Windows 用户目录。
std::filesystem::path SettingsPath() {
  char* dir = SDL_GetPrefPath("", "virtual-gamepad");
  auto path = std::filesystem::u8path(dir ? dir : ".");
  SDL_free(dir);
  return path / "settings.conf";
}
#else
std::string SettingsDir() {
  const char* xdg_config = std::getenv("XDG_CONFIG_HOME");
  if (xdg_config && xdg_config[0] != '\0') {
    return std::string(xdg_config) + "/virtual_gamepad_linux";
  }
  const char* home = std::getenv("HOME");
  if (home && home[0] != '\0') {
    return std::string(home) + "/.config/virtual_gamepad_linux";
  }
  return ".";
}

std::string SettingsPath() {
  return SettingsDir() + "/settings.conf";
}

void EnsureSettingsDir() {
  const char* home = std::getenv("HOME");
  if (home && home[0] != '\0') {
    std::string config_dir = std::string(home) + "/.config";
    mkdir(config_dir.c_str(), 0755);
  }
  mkdir(SettingsDir().c_str(), 0755);
}

#endif

void LoadUiSettings() {
  std::ifstream file(SettingsPath());
  std::string key;
  float value = kDefaultScale;
  while (file >> key >> value) {
    if (key == "scale") {
      g_ui_scale = std::clamp(value, kMinScale, kMaxScale);
    }
  }
}

void SaveUiSettings() {
#if !defined(_WIN32) && !defined(VGP_ZOOM_TEST)
  EnsureSettingsDir();
#endif
  std::ofstream file(SettingsPath(), std::ios::trunc);
  if (!file.is_open()) {
    return;
  }
  file << "scale " << g_ui_scale << "\n";
}

// ---- 几何 helper ---------------------------------------------------------

ImVec2 StickFromMouse(const ImVec2& c, const ImVec2& m, float r, float* x, float* y) {
  float dx = (m.x - c.x) / r, dy = (c.y - m.y) / r, len = std::sqrt(dx*dx + dy*dy);
  if (len > 1.0f) { dx /= len; dy /= len; }
  *x = dx; *y = dy;
  return ImVec2(c.x + dx * r, c.y - dy * r);
}

bool ResizePanel(SDL_Window* window, int width, int height, ZoomAnchor& anchor) {
#ifdef _WIN32
  SDL_SysWMinfo info{};
  SDL_VERSION(&info.version);
  if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS ||
      !win_resize::Resize(window, info.info.win.window, width, height, anchor)) return false;
#else
  int x, y, w, h;
  SDL_GetWindowPosition(window, &x, &y);
  SDL_GetWindowSize(window, &w, &h);
  ZoomAnchor::Point minimum{INT_MIN, INT_MIN};
  int top = 0, left = 0;
  SDL_GetWindowBordersSize(window, &top, &left, nullptr, nullptr);
  SDL_Rect bounds;
  if (SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(window), &bounds) == 0) {
    minimum = {bounds.x + left, bounds.y + top};
  }
  const auto pos = anchor.Resize({x, y}, w, h, width, height, minimum);
#if defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
  // X11 下 SDL 分两次移动和缩放会分别等待窗口管理器。一次提交位置与尺寸，
  // 同时更新固定大小约束，避免右下角按钮先移动再回到光标下。
  SDL_SysWMinfo wm{};
  SDL_VERSION(&wm.version);
  if (SDL_GetWindowWMInfo(window, &wm) && wm.subsystem == SDL_SYSWM_X11) {
    auto* display = wm.info.x11.display;
    const auto xid = wm.info.x11.window;
    XSizeHints hints{};
    long supplied = 0;
    if (XGetWMNormalHints(display, xid, &hints, &supplied)) {
      hints.flags |= PMinSize | PMaxSize;
      hints.min_width = hints.max_width = width;
      hints.min_height = hints.max_height = height;
      XSetWMNormalHints(display, xid, &hints);
      // SDL 返回客户区原点，X11 窗口管理器按含标题栏的外框定位。
      XMoveResizeWindow(display, xid, pos.x - left, pos.y - top, width, height);
      XFlush(display);

      // SDL 收到窗口变更事件后才会更新绘制尺寸。只收集事件，不取走排队的点击。
      // 等待至多一个刷新周期，未确认时回退到 SDL 的同步调整。
      const Uint32 start = SDL_GetTicks();
      for (;;) {
        SDL_PumpEvents();
        SDL_GetWindowSize(window, &w, &h);
        if (w == width && h == height) return true;
        if (SDL_GetTicks() - start >= 8) break;
        SDL_Delay(1);
      }
    }
  }
#endif
  SDL_SetWindowSize(window, width, height);
  SDL_SetWindowPosition(window, pos.x, pos.y);
#endif
  return true;
}

// ---- 基础绘制 ------------------------------------------------------------

void DrawArrow(ImDrawList* d, const ImVec2& c, float s, int dir, ImU32 col) {
  float hw = s * 0.55f, hh = s * 0.7f; ImVec2 p1, p2, p3;
  if      (dir == 0) { p1 = ImVec2(c.x, c.y - s); p2 = ImVec2(c.x - hw, c.y + hh); p3 = ImVec2(c.x + hw, c.y + hh); }
  else if (dir == 1) { p1 = ImVec2(c.x, c.y + s); p2 = ImVec2(c.x - hw, c.y - hh); p3 = ImVec2(c.x + hw, c.y - hh); }
  else if (dir == 2) { p1 = ImVec2(c.x - s, c.y); p2 = ImVec2(c.x + hh, c.y - hw); p3 = ImVec2(c.x + hh, c.y + hw); }
  else               { p1 = ImVec2(c.x + s, c.y); p2 = ImVec2(c.x - hh, c.y - hw); p3 = ImVec2(c.x - hh, c.y + hw); }
  d->AddTriangleFilled(p1, p2, p3, col);
}

// 让标签和命中区域共用中心点，在非整数缩放下也对齐到整像素。
void CenterText(ImDrawList* d, ImVec2 center, ImU32 color, const char* label) {
  const auto size = ImGui::CalcTextSize(label);
  d->AddText({std::round(center.x - size.x/2), std::round(center.y - size.y/2)}, color, label);
}

// AddRect 会将描边中心向内偏移半个逻辑像素。只对齐细边框的中心，
// 保留圆角抗锯齿、原始线宽和控件的布局及命中范围。
void DrawControlBorder(ImDrawList* draw, ImVec2 lo, ImVec2 hi, ImU32 color,
                       float rounding, float width) {
  const auto scale = ImGui::GetIO().DisplayFramebufferScale;
  // ImGui 抗锯齿线宽最小为 1 个逻辑像素。更宽的线保留原来的跨像素覆盖。
  const bool thin = std::max(width, 1.f) * std::min(scale.x, scale.y) <= 1.5f;
  auto align = [thin](float edge, float offset, float density) {
    if (!thin || density <= 0) return edge;
    return (std::floor((edge + offset) * density) + 0.5f) / density - offset;
  };
  lo = {align(lo.x, 0.5f, scale.x), align(lo.y, 0.5f, scale.y)};
  hi = {align(hi.x, -0.5f, scale.x), align(hi.y, -0.5f, scale.y)};
  draw->AddRect(lo, hi, color, rounding, 0, width);
}

void DrawPanel(ImDrawList* d, const ImVec2& mn, const ImVec2& mx,
               ImU32 fill, ImU32 border, float rounding, float border_thickness) {
  d->AddRectFilled(mn, mx, fill, rounding);
  if (border_thickness > 0.0f) {
    d->AddRect(mn, mx, border, rounding, 0, border_thickness);
  }
}

// ---- 状态屏：工程级信息面板 ---------------------------------------------

// 两块状态屏共用底色、标题栏和默认字号，缩放只改变布局。
void DrawConsoleFrame(ImDrawList* d, ImVec2 mn, ImVec2 mx, float header_h) {
  DrawPanel(d, mn, mx, kPanel2, kHairline, S(10), S(1));
  const ImVec2 end(mx.x, mn.y + header_h);
  d->AddRectFilled(mn, end, kPanelSink, S(10), ImDrawFlags_RoundCornersTop);
  d->AddLine({mn.x + S(6), end.y}, {mx.x - S(6), end.y}, kHairline, S(1));
}

float DrawStatus(ImDrawList* d, float x, float y, const char* title,
                 const char* state, ImU32 color) {
  const float top = y - ImGui::GetTextLineHeight() * 0.5f;
  d->AddText({x, top}, kTextDim, title);
  x += ImGui::CalcTextSize(title).x + S(10);
  d->AddCircleFilled({x + S(4), y}, S(4), color, 20);
  x += S(14);
  d->AddText({x, top}, color, state);
  return x + ImGui::CalcTextSize(state).x;
}

void DrawNetworkConsole(ImDrawList* d, const SettingsPanel& settings,
                        float center, float top, float bottom) {
  const auto& profile = settings.active();
  // 竖屏跟随已应用的网络开关，停止发送后仍显示待机状态。
  if (!profile.network_output) return;
  const auto stats = settings.stats();

  const float w = std::max(118.f, std::round(S(160)));
  const float h = std::max(138.f, std::round(S(250)));
  const float x = std::round(center - w/2);
  const float y = std::round((top + bottom - h)/2);
  const float left = x + S(14), right = x + w - S(14);
  const float header = std::max(20.f, S(28));
  DrawConsoleFrame(d, {x,y}, {x+w,y+h}, header);
  const float title_width = ImGui::CalcTextSize("UDP").x + S(24) + ImGui::CalcTextSize(stats.status()).x;
  DrawStatus(d, std::round(center-title_width/2), y+header/2, "UDP", stats.status(),
             !stats.error.empty() ? kError : stats.running ? kAccent : kWarn);

  // 地址块和状态行共用 SYSTEM 中线，下方四行等高，数值按右侧对齐。
  const float divider = y + std::round(h * 0.42f);
  const float row_h = (y + h - divider) / 4;
  auto label = [&](float at, float cy, ImU32 color, const std::string& value) {
    d->AddText({std::round(at), std::round(cy - ImGui::GetTextLineHeight()/2)}, color, value.c_str());
  };
  auto centered = [&](float cy, ImU32 color, const std::string& value) {
    label(center - ImGui::CalcTextSize(value.c_str()).x/2, cy, color, value);
  };
  const float target_y = (y + header + divider)/2;
  const auto& host = profile.host;
  if (ImGui::CalcTextSize(host.c_str()).x > right-left) {
    const size_t split = host.find('.',host.find('.')+1) + 1;
    const float step = ImGui::GetTextLineHeight();
    centered(target_y-step, kTextMute, "TARGET");
    centered(target_y, kTextMono, host.substr(0,split));
    centered(target_y+step, kTextMono, host.substr(split));
  } else {
    const float gap = std::max(8.f, S(11));
    centered(target_y-gap, kTextMute, "TARGET");
    centered(target_y+gap, kTextMono, host);
  }
  auto pair = [&](int row, const char* key, const std::string& value, ImU32 color) {
    const float cy = divider + (row + 0.5f) * row_h;
    label(left, cy, kTextMute, key);
    label(right - ImGui::CalcTextSize(value.c_str()).x, cy, color, value);
  };
  d->AddLine({left,divider}, {right,divider}, kHairline, S(1));
  pair(0, "PORT", std::to_string(profile.port), kTextMono);
  pair(1, "RATE", std::to_string(stats.rate)+" Hz", kTextMono);
  auto count = [](uint64_t n) {
    if (n >= 1000000000) return std::to_string(n/1000000000)+"G";
    if (n >= 1000000) return std::to_string(n/1000000)+"M";
    return std::to_string(n);
  };
  pair(2, "TX", count(stats.sent), kTextMono);
  pair(3, "ERR", count(stats.errors), stats.errors ? kError : kTextMono);
}

void DrawConsole(ImDrawList* d, const ImVec2& mn, const ImVec2& mx,
                 const GamepadState& st, const VirtualGamepadDevice& dev, bool enabled) {
  const bool is_error = enabled && !dev.error().empty();

  const float header_h = std::max(16.f, S(28));
  DrawConsoleFrame(d, mn, mx, header_h);
  const float ly = mn.y + header_h * 0.5f;
  const char* state_text = !enabled ? "OFF" : is_error ? "ERROR" : (dev.ready() ? "READY" : "DISCONNECTED");
  const ImU32 state_color = is_error ? kError : (dev.ready() ? kAccent : kWarn);
  const float version_x = DrawStatus(d, mn.x + S(14), ly, "STATUS", state_text, state_color) + S(14);
  char version_buf[24];
  std::snprintf(version_buf, sizeof(version_buf), "v%s", kAppVersion);
  d->AddText(ImVec2(version_x, ly - ImGui::CalcTextSize(version_buf).y * 0.5f),
             kTextMute, version_buf);

  // 右侧：设备诊断行 — 从右往左排版避免长字符串挤压。
  char id_buf[20];
  std::snprintf(id_buf, sizeof(id_buf), "0x%04X:0x%04X",
                VirtualGamepadDevice::kVendorId, VirtualGamepadDevice::kProductId);
#ifndef _WIN32
  char fd_buf[20];
  std::snprintf(fd_buf, sizeof(fd_buf), "fd=%d", dev.fd());
#endif
  const std::string path = dev.device_path().empty() ? "(none)" : dev.device_path();
  std::string dev_line = path;

  float rx = mx.x - S(14);
  auto right_text = [&](const char* s, ImU32 col) {
    float w = ImGui::CalcTextSize(s).x;
    rx -= w;
    d->AddText(ImVec2(rx, ly - ImGui::CalcTextSize(s).y * 0.5f), col, s);
  };
  // 纯 UDP 和待机时仍保留设备诊断行，左侧 OFF 表示虚拟输出已关闭。
  const float version_end = version_x + ImGui::CalcTextSize(version_buf).x;
  if (rx - ImGui::CalcTextSize(id_buf).x > version_end + S(10)) {
    right_text(id_buf, kTextMute);
    rx -= S(12);
#ifndef _WIN32
    right_text(fd_buf, dev.ready() ? kTextMono : kTextDim);
    rx -= S(12);
#endif
    if (rx - ImGui::CalcTextSize(dev_line.c_str()).x - ImGui::CalcTextSize("DEV").x >
        version_end + S(20)) {
      right_text(dev_line.c_str(), dev.ready() ? kTextMono : kTextDim);
      rx -= S(10);
      right_text("DEV", kTextDim);
    }
  }

  // body
  const ImVec2 bmn(mn.x, mn.y + header_h);
  const ImVec2 bmx = mx;

  if (is_error) {
    // 错误模式：errno 行 + 原始错误文本（自动换行）
    char eb[64];
#ifdef _WIN32
    std::snprintf(eb, sizeof(eb), "VIIPER 0x%08X", dev.last_error_code());
#else
    std::snprintf(eb, sizeof(eb), "errno=%d  %s", dev.last_errno(), ErrnoSymbol(dev.last_errno()));
#endif
    d->AddText(ImVec2(bmn.x + S(14), bmn.y + S(10)), kError, eb);
    d->AddRectFilled(ImVec2(bmn.x + S(10), bmn.y + S(34)),
                     ImVec2(bmx.x - S(10), bmx.y - S(10)), kErrorSoft, S(6));
    // 错误原文：用 AddText 不带 wrap，逐行手动 wrap 一遍。
    const std::string& raw = dev.error();
    const float pad_l = S(18), pad_r = S(18), tx = bmn.x + pad_l;
    float ty = bmn.y + S(40);
    const float max_w = (bmx.x - pad_r) - tx;
    size_t cursor = 0;
    while (cursor < raw.size() && ty < bmx.y - S(8)) {
      // 估算这一行能塞多少字符
      size_t lo = 1, hi = raw.size() - cursor;
      while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        if (ImGui::CalcTextSize(raw.c_str() + cursor, raw.c_str() + cursor + mid).x <= max_w) lo = mid;
        else hi = mid - 1;
      }
      // 优先在空格处折行
      size_t take = lo;
      if (cursor + take < raw.size()) {
        size_t back = take;
        while (back > take / 2 && raw[cursor + back] != ' ' && raw[cursor + back] != ':' && raw[cursor + back] != ',') back--;
        if (back > take / 2) take = back + 1;
      }
      std::string line = raw.substr(cursor, take);
      d->AddText(ImVec2(tx, ty), kTextPrimary, line.c_str());
      ty += ImGui::GetTextLineHeight() + S(2);
      cursor += take;
    }
    return;
  }

  // 正常模式：6 路轴的等距三列 × 两行 + 进度条
  const float gap = S(20);
  const float bw = (bmx.x - bmn.x - 2*S(18) - 2*gap) / 3;
  const float cell_w = bw + gap;
  const float row_h = (bmx.y - bmn.y)/2;
  const float bh = S(5);
  const float group_h = ImGui::GetTextLineHeight() + S(5) + bh;
  const float row_y0 = bmn.y + (row_h - group_h)/2;
  const float row_y1 = row_y0 + row_h;

  auto Axis = [&](float cx, float cy, const char* name, float v, bool bipolar) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%s %+6.3f", name, v);
    CenterText(d, {cx + bw/2, cy + ImGui::GetTextLineHeight()/2}, kTextMono, buf);
    // 进度条
    const float by = std::round(cy + group_h - bh);
    d->AddRectFilled(ImVec2(cx, by), ImVec2(cx + bw, by + bh), kPanelSink, S(2));
    if (bipolar) {
      float mid = cx + bw * 0.5f;
      d->AddLine(ImVec2(mid, by - S(1)), ImVec2(mid, by + bh + S(1)), kHairline, S(1));
      float fill = std::min(1.0f, std::abs(v)) * bw * 0.5f;
      if (fill > 1.0f) {
        float fx = v > 0 ? mid : mid - fill;
        d->AddRectFilled(ImVec2(fx, by), ImVec2(fx + fill, by + bh), kAccent, S(2));
      }
    } else {
      float fill = std::max(0.0f, std::min(1.0f, v)) * bw;
      if (fill > 1.0f) {
        d->AddRectFilled(ImVec2(cx, by), ImVec2(cx + fill, by + bh), kAccent, S(2));
      }
    }
  };

  const float c0 = bmn.x + S(18);
  const float c1 = c0 + cell_w;
  const float c2 = c1 + cell_w;
  Axis(c0, row_y0, "LX", st.lx, true);
  Axis(c1, row_y0, "LY", st.ly, true);
  Axis(c2, row_y0, "LT", st.lt, false);
  Axis(c0, row_y1, "RX", st.rx, true);
  Axis(c1, row_y1, "RY", st.ry, true);
  Axis(c2, row_y1, "RT", st.rt, false);
}

// ---- 控件 ----------------------------------------------------------------

void DrawBumper(const char* label, const ImVec2& pos, const ImVec2& sz,
                bool* pressed, ButtonMemory* mem, bool hold_mode) {
  ImGui::SetCursorPos(pos); ImGui::PushID(label);
  ImGui::InvisibleButton("bumper", sz);
  bool dn = ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
  if (hold_mode && ImGui::IsItemClicked(ImGuiMouseButton_Left)) mem->latched = !mem->latched;
  bool hv = ImGui::IsItemHovered();
  *pressed = DigitalPressed(dn, *mem, hold_mode);
  const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
  ImDrawList* d = ImGui::GetWindowDrawList();
  const float r = S(7);
  ImU32 fill = *pressed ? kAccent : (hv ? kPanel2 : kPanel);
  ImU32 bd = *pressed ? kAccentBd : kHairline;
  d->AddRectFilled(mn, mx, fill, r);
  DrawControlBorder(d, mn, mx, bd, r, S(1.2f));
  ImU32 tc = *pressed ? IM_COL32(0x0B,0x0D,0x11,0xFF) : kTextPrimary;
  CenterText(d, {(mn.x + mx.x)/2, (mn.y + mx.y)/2}, tc, label);
  ImGui::PopID();
}

void DrawTriggerBar(const char* label, const ImVec2& pos, const ImVec2& sz, float* val) {
  ImGui::SetCursorPos(pos); ImGui::PushID(label);
  ImGui::InvisibleButton("trigger", sz);
  ImDrawList* d = ImGui::GetWindowDrawList();
  const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
  if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    float f = (ImGui::GetIO().MousePos.x - mn.x) / sz.x;
    *val = std::max(0.0f, std::min(1.0f, f));
  }
  const float r = S(5);
  d->AddRectFilled(mn, mx, kPanelSink, r);
  float fw = sz.x * (*val);
  if (fw > 2.0f) d->AddRectFilled(mn, ImVec2(mn.x + fw, mx.y), kAccent, r);
  // 刻度只占上下边缘，填充跨过居中的文字时按背景切换前景色。
  const ImVec2 center((mn.x+mx.x)/2, (mn.y+mx.y)/2);
  d->AddLine({center.x,mn.y}, {center.x,mn.y+S(3)}, kHairline, S(1));
  d->AddLine({center.x,mx.y-S(3)}, {center.x,mx.y}, kHairline, S(1));
  DrawControlBorder(d, mn, mx, kHairline, r, S(1));
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%s %4.2f", label, *val);
  const float edge = mn.x + (fw > 2.f ? fw : 0.f);
  if (edge < mx.x) {
    d->PushClipRect({edge,mn.y}, mx, true);
    CenterText(d, center, kTextMute, buf);
    d->PopClipRect();
  }
  if (fw > 2.f) {
    d->PushClipRect(mn, {edge,mx.y}, true);
    CenterText(d, center, kPanelSink, buf);
    d->PopClipRect();
  }
  ImGui::PopID();
}

void DrawCenterButton(const char* label, const ImVec2& pos, const ImVec2& sz,
                      bool* pressed, ButtonMemory* mem, bool hold_mode) {
  ImGui::SetCursorPos(pos); ImGui::PushID(label);
  ImGui::InvisibleButton("center", sz);
  bool dn = ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
  bool hv = ImGui::IsItemHovered();
  if (hold_mode && ImGui::IsItemClicked(ImGuiMouseButton_Left)) mem->latched = !mem->latched;
  *pressed = DigitalPressed(dn, *mem, hold_mode);
  const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
  ImDrawList* d = ImGui::GetWindowDrawList();
  const float r = sz.y * 0.5f;
  ImU32 fill = *pressed ? kAccent : (hv ? kPanel2 : kPanel);
  ImU32 bd = *pressed ? kAccentBd : kHairline;
  d->AddRectFilled(mn, mx, fill, r);
  DrawControlBorder(d, mn, mx, bd, r, S(1));
  ImU32 tc = *pressed ? IM_COL32(0x0B,0x0D,0x11,0xFF) : kTextMute;
  CenterText(d, {(mn.x + mx.x)/2, (mn.y + mx.y)/2}, tc, label);
  ImGui::PopID();
}

bool DrawToolbarButton(const char* label, const ImVec2& pos, const ImVec2& sz,
                       bool pressed = false) {
  ImGui::SetCursorPos(pos); ImGui::PushID(label);
  ImGui::InvisibleButton("toolbar_btn", sz);
  bool hv = ImGui::IsItemHovered();
  bool dn = pressed || (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left));
  bool cl = ImGui::IsItemClicked(ImGuiMouseButton_Left);
  const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
  ImDrawList* d = ImGui::GetWindowDrawList();
  const float r = S(7);
  ImU32 fill = dn ? kAccent : (hv ? kPanel2 : kPanel);
  ImU32 bd = dn ? kAccentBd : kHairline;
  d->AddRectFilled(mn, mx, fill, r);
  DrawControlBorder(d, mn, mx, bd, r, S(1));
  ImU32 tc = dn ? IM_COL32(0x0B,0x0D,0x11,0xFF) : kTextPrimary;
  CenterText(d, {(mn.x + mx.x)/2, (mn.y + mx.y)/2}, tc, label);
  ImGui::PopID();
  return cl;
}

bool DrawToolbarToggle(const char* label, const ImVec2& pos, const ImVec2& sz, bool* value) {
  ImGui::SetCursorPos(pos); ImGui::PushID(label);
  ImGui::InvisibleButton("toolbar_tg", sz);
  bool changed = false;
  if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
    *value = !*value;
    changed = true;
  }
  bool hv = ImGui::IsItemHovered();
  const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
  ImDrawList* d = ImGui::GetWindowDrawList();
  const float r = S(7);
  ImU32 fill = *value ? kAccentSoft : (hv ? kPanel2 : kPanel);
  ImU32 bd = *value ? kAccent : kHairline;
  d->AddRectFilled(mn, mx, fill, r);
  DrawControlBorder(d, mn, mx, bd, r, S(1));
  const float dot_r = std::max(3.f, S(4.5f));
  const float gap = std::max(4.f, S(7));
  const float label_w = ImGui::CalcTextSize(label).x;
  const float left = (mn.x + mx.x - 2*dot_r - gap - label_w)/2;
  const ImVec2 dot(left + dot_r, (mn.y + mx.y)/2);
  d->AddCircleFilled(dot, dot_r, *value ? kAccent : kTextDim, 20);
  if (*value) d->AddCircle(dot, dot_r + 2, kAccentGlow, 24, S(1.5f));
  CenterText(d, {left + 2*dot_r + gap + label_w/2, dot.y},
             *value ? kTextPrimary : kTextMute, label);
  ImGui::PopID();
  return changed;
}

// ---- 摇杆 ----------------------------------------------------------------

void DrawStick(const char* label, const char* click_name,
               const ImVec2& center, float radius,
               float* x, float* y, bool* clicked,
               StickMemory* stk, ButtonMemory* btn, bool hold_mode) {
  const float pad = S(5);
  ImGui::SetCursorPos(ImVec2(center.x - radius - pad, center.y - radius - pad));
  ImGui::PushID(label);
  ImVec2 bs(radius * 2 + pad * 2, radius * 2 + pad * 2);
  ImGui::InvisibleButton("stick_area", bs);
  bool active = ImGui::IsItemActive(), down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
  bool dbl = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

  ImDrawList* d = ImGui::GetWindowDrawList();
  ImVec2 sc = center;  // 整个 ImGui 窗口位于 (0,0)，cursor 与 draw 坐标对齐

  // knob 位置
  ImVec2 knob = sc;
  bool moved = false;
  if (stk->locked) {
    *x = stk->lock_x; *y = stk->lock_y;
    knob = ImVec2(sc.x + (*x) * radius, sc.y - (*y) * radius);
    moved = true;
  } else if (active && down) {
    knob = StickFromMouse(sc, ImGui::GetIO().MousePos, radius, x, y);
    stk->last_x = *x; stk->last_y = *y;
    moved = (std::abs(*x) > 0.001f || std::abs(*y) > 0.001f);
  } else {
    *x = 0.0f; *y = 0.0f;
  }

  // 双击切换锁定
  if (dbl) {
    if (stk->locked) {
      stk->locked = false; *x = 0.0f; *y = 0.0f; knob = sc; moved = false;
    } else {
      stk->locked = true;
      stk->lock_x = (active && down) ? *x : stk->last_x;
      stk->lock_y = (active && down) ? *y : stk->last_y;
      *x = stk->lock_x; *y = stk->lock_y;
      knob = ImVec2(sc.x + (*x) * radius, sc.y - (*y) * radius);
      moved = true;
    }
  }

  // 双击处理后再画底盘，三条圆环与中央 L 在同一帧切换。
  const ImU32 guide = stk->locked ? IM_COL32(0x6F,0xE3,0xC2,0x99) : kHairlineDim;
  d->AddCircleFilled(sc, radius, kPanelSink, 64);
  d->AddCircle(sc, radius, stk->locked ? kAccent : kHairline, 64, S(1.2f));
  d->AddCircle(sc, radius * 0.66f, guide, 56, S(1));
  d->AddCircle(sc, radius * 0.33f, guide, 48, S(1));

  // 旋钮：底下软阴影 + 主体 + 高光点；激活时改 teal
  d->AddCircleFilled(ImVec2(knob.x, knob.y + S(2)), S(15), IM_COL32(0,0,0,0x55), 24);
  d->AddCircleFilled(knob, S(15), moved ? kAccent : IM_COL32(0x4F,0x57,0x66,0xFF), 28);
  d->AddCircle(knob, S(15), moved ? kAccentBd : kHairline, 28, S(1));
  d->AddCircleFilled(ImVec2(knob.x - S(15) * 0.30f, knob.y - S(15) * 0.30f),
                     S(15) * 0.24f, IM_COL32(0xFF,0xFF,0xFF,0x22), 18);

  if (stk->locked) {
    // 与 LS/RS 共用当前字体和字号。旋钮遮住部分字形时，用深色描边保持可读。
    const ImVec2 size = ImGui::CalcTextSize("L");
    const float extent = std::hypot(size.x, size.y) * 0.5f;
    const float offset = std::hypot(knob.x - sc.x, knob.y - sc.y);
    const bool covered = offset + extent <= S(15);
    if (!covered && offset < S(15) + extent) {
      CenterText(d, {sc.x - 1, sc.y}, kPanelSink, "L");
      CenterText(d, {sc.x + 1, sc.y}, kPanelSink, "L");
      CenterText(d, {sc.x, sc.y - 1}, kPanelSink, "L");
      CenterText(d, {sc.x, sc.y + 1}, kPanelSink, "L");
    }
    CenterText(d, sc, covered ? kPanelSink : kAccent, "L");
  }

  // 标签 + 坐标读数（在 well 下方）
  char coord[32];
  std::snprintf(coord, sizeof(coord), "%+5.2f, %+5.2f", *x, *y);
  const ImVec2 ls = ImGui::CalcTextSize(label);
  // 摇杆名和独立按压键作为一组居中，坐标保持在摇杆正下方。
  const float cbw = std::max(24.f, S(38)), cbh = std::max(14.f, S(18));
  const float gap = std::max(5.f, S(9));
  const float group_left = sc.x - (ls.x + gap + cbw)/2;
  const float label_center = sc.y + radius + S(10) + ls.y/2;
  CenterText(d, {group_left + ls.x/2, label_center}, kTextMute, label);
  CenterText(d, {sc.x, label_center + ls.y + S(2)}, kTextMono, coord);
  const float cbx = std::round(group_left + ls.x + gap);
  const float cby = std::round(label_center - cbh/2);
  ImGui::SetCursorPos(ImVec2(cbx, cby)); ImGui::PushID("click");
  ImGui::InvisibleButton("click_btn", ImVec2(cbw, cbh));
  bool cd = ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
  if (hold_mode && ImGui::IsItemClicked(ImGuiMouseButton_Left)) btn->latched = !btn->latched;
  *clicked = DigitalPressed(cd, *btn, hold_mode);
  const ImVec2 cmn = ImGui::GetItemRectMin(), cmx = ImGui::GetItemRectMax();
  d->AddRectFilled(cmn, cmx, *clicked ? kAccent : kPanel, cbh * 0.5f);
  DrawControlBorder(d, cmn, cmx, *clicked ? kAccentBd : kHairline, cbh * 0.5f, S(1));
  ImU32 tc = *clicked ? IM_COL32(0x0B,0x0D,0x11,0xFF) : kTextMute;
  CenterText(d, {(cmn.x + cmx.x)/2, (cmn.y + cmx.y)/2}, tc, click_name);
  ImGui::PopID();

  ImGui::PopID();
}

// ---- D-pad ---------------------------------------------------------------

void DrawDpad(const ImVec2& center, float arm,
              bool* up, bool* down, bool* left, bool* right,
              ButtonMemory* um, ButtonMemory* dm,
              ButtonMemory* lm, ButtonMemory* rm, bool hold_mode) {
  const float h = arm * 0.5f;
  ImDrawList* d = ImGui::GetWindowDrawList();
  struct DB { const char* id; ImVec2 p; int dir; bool* s; ButtonMemory* m; };
  DB btns[] = {
    {"dU", ImVec2(center.x - h, center.y - arm - h), 0, up,    um},
    {"dD", ImVec2(center.x - h, center.y + h),       1, down,  dm},
    {"dL", ImVec2(center.x - arm - h, center.y - h), 2, left,  lm},
    {"dR", ImVec2(center.x + h, center.y - h),       3, right, rm},
  };
  for (auto& b : btns) {
    ImGui::SetCursorPos(b.p); ImGui::PushID(b.id);
    ImGui::InvisibleButton("dbtn", ImVec2(arm, arm));
    bool dn = ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    bool hv = ImGui::IsItemHovered();
    if (hold_mode && ImGui::IsItemClicked(ImGuiMouseButton_Left)) b.m->latched = !b.m->latched;
    *b.s = DigitalPressed(dn, *b.m, hold_mode);
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    bool on = *b.s;
    ImU32 fill = on ? kAccent : (hv ? kPanel2 : kPanel);
    ImU32 bd = on ? kAccentBd : kHairline;
    d->AddRectFilled(mn, mx, fill, S(6));
    DrawControlBorder(d, mn, mx, bd, S(6), S(1));
    ImVec2 ac((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
    DrawArrow(d, ac, arm * 0.22f, b.dir, on ? IM_COL32(0x0B,0x0D,0x11,0xFF) : kTextMute);
    ImGui::PopID();
  }
  // 中心方块（视觉黏合）
  ImVec2 cm(center.x - h, center.y - h), cM(center.x + h, center.y + h);
  bool any = *up || *down || *left || *right;
  d->AddRectFilled(cm, cM, any ? kAccentSoft : kPanelSink, S(2));
  DrawControlBorder(d, cm, cM, any ? kAccent : kHairlineDim, S(2), S(1));

  // 标签
  d->AddText(ImVec2(center.x - ImGui::CalcTextSize("D-PAD").x * 0.5f,
                    center.y + arm * 1.5f + S(13)),
             kTextMicro, "D-PAD");
}

// ---- ABXY ----------------------------------------------------------------

void DrawFaceButtons(const ImVec2& center, float radius, float spacing,
                     bool* a, bool* b, bool* x, bool* y,
                     ButtonMemory* am, ButtonMemory* bm,
                     ButtonMemory* xm, ButtonMemory* ym, bool hold_mode) {
  ImDrawList* d = ImGui::GetWindowDrawList();
  // 微弱十字 guide
  d->AddLine(ImVec2(center.x, center.y - spacing + radius), ImVec2(center.x, center.y + spacing - radius), kHairlineDim, S(1.5f));
  d->AddLine(ImVec2(center.x - spacing + radius, center.y), ImVec2(center.x + spacing - radius, center.y), kHairlineDim, S(1.5f));

  float dd = radius * 2;
  ImVec2 btn(dd, dd);
  struct FB { const char* l; ImVec2 p; ImU32 c; bool* s; ButtonMemory* m; };
  FB fbs[] = {
    {"Y", ImVec2(center.x - radius, center.y - spacing - radius), kFaceY, y, ym},
    {"A", ImVec2(center.x - radius, center.y + spacing - radius), kFaceA, a, am},
    {"X", ImVec2(center.x - spacing - radius, center.y - radius), kFaceX, x, xm},
    {"B", ImVec2(center.x + spacing - radius, center.y - radius), kFaceB, b, bm},
  };
  for (auto& fb : fbs) {
    ImGui::SetCursorPos(fb.p); ImGui::PushID(fb.l);
    ImGui::InvisibleButton("face", btn);
    bool dn = ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    bool hv = ImGui::IsItemHovered();
    if (hold_mode && ImGui::IsItemClicked(ImGuiMouseButton_Left)) fb.m->latched = !fb.m->latched;
    *fb.s = DigitalPressed(dn, *fb.m, hold_mode);
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    const ImVec2 bc((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
    bool on = *fb.s;
    // 外圈 ring + 内填充
    if (on) {
      // 按下：accent 外圈光晕 + 主体填色 + thin 内描边
      d->AddCircleFilled(bc, radius + S(3), kAccentGlow, 32);
      d->AddCircleFilled(bc, radius, fb.c, 32);
      d->AddCircle(bc, radius, kAccentBd, 32, S(1.4f));
    } else {
      d->AddCircleFilled(bc, radius, hv ? IM_COL32(0x18,0x1D,0x26,0xFF) : kPanel, 32);
      d->AddCircle(bc, radius, fb.c, 32, S(1.6f));
    }
    CenterText(d, bc, on ? kTextPrimary : fb.c, fb.l);
    ImGui::PopID();
  }

  d->AddText(ImVec2(center.x - ImGui::CalcTextSize("ABXY").x * 0.5f,
                    center.y + spacing + radius + S(12)),
             kTextMicro, "ABXY");
}

// ---- 重置 ----------------------------------------------------------------

void ResetState(GamepadState* st) { *st = GamepadState{}; }

}  // namespace

struct ControllerUi::Impl {
  UiMemory memory;
  SettingsPanel settings{std::filesystem::path(SettingsPath()).parent_path()};
  ZoomAnchor zoom_anchor;
  int pending_zoom = 0;
  float previous_scale = 0;
  int held_zoom = 0;
  bool settings_dirty = false;
#ifndef _WIN32
  Uint32 last_zoom = 0;
#endif
};

ControllerUi::ControllerUi(bool network_only) : impl_(std::make_unique<Impl>()) {
  LoadUiSettings();
  if (network_only) impl_->settings.NetworkOnly();
}

void ControllerUi::InitFonts([[maybe_unused]] float density) {
  // Windows 的 ImGui 1.90 要求在首帧之前创建字体，缩放时只切换引用。
  auto* atlas = ImGui::GetIO().Fonts;
  for (int step = 0; step <= kLastStep; ++step) {
    const float px = FontPixels(step);
    ImFontConfig config;
    config.SizePixels = px;
#ifdef _WIN32
    // ImGui 1.90 构建图集时会截断字号，用密度和字体缩放分别补回物理、逻辑尺寸。
    config.SizePixels = std::round(px);
    const float fraction = px / config.SizePixels;
    config.RasterizerDensity = density * fraction;
#endif
    config.OversampleH = config.OversampleV = 1;
    config.PixelSnapH = false;
#if IMGUI_VERSION_NUM >= 19200
    // 1.92 按整像素烘焙，按默认字体 7:13 的宽高比补回小数部分。
    config.GlyphExtraAdvanceX = (px - std::round(px)) * (7.f / 13.f);
#endif
    config.RasterizerMultiply = 1.f + std::max(0.f, 13.f - px) * 0.115f;
    fonts[step] = atlas->AddFontDefault(&config);
#ifdef _WIN32
    fonts[step]->Scale = fraction;
#endif
  }
  ImGui::GetIO().FontDefault = fonts[kDefaultStep];
}

bool ControllerUi::settings_open() const { return impl_->settings.open(); }
bool ControllerUi::virtual_enabled() const { return impl_->settings.active().virtual_output; }

void ControllerUi::ToggleSettings(GamepadState* state) {
  impl_->held_zoom = 0;
  impl_->settings.Toggle();
  // 编辑时释放锁定和瞬时输入，禁止把旧速度传给新目标。
  impl_->memory = {};
  *state = {};
  impl_->settings.Submit(*state);
}

void ControllerUi::StopNetwork() { impl_->settings.Stop(); }

ControllerUi::~ControllerUi() {
  if (impl_->settings_dirty) SaveUiSettings();
}

bool ControllerUi::HandleZoomEvent(const SDL_Event& event) {
  // 按下事件自带客户区坐标。直接命中缩放按钮，避免窗口移动后 ImGui
  // 再用上一帧鼠标位置判定。按下和松开成对消费，其他输入仍由 ImGui 处理。
  if (event.type == SDL_WINDOWEVENT &&
      (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
       event.window.event == SDL_WINDOWEVENT_MINIMIZED)) impl_->held_zoom = 0;
  if (event.type != SDL_MOUSEBUTTONDOWN && event.type != SDL_MOUSEBUTTONUP) return false;
  if (event.button.button != SDL_BUTTON_LEFT) return false;
  if (event.type == SDL_MOUSEBUTTONUP) {
    const bool consumed = impl_->held_zoom != 0;
    impl_->held_zoom = 0;
    return consumed;
  }
  if (settings_open()) return false;
  const float y = window_height() - kZoomBottom - kZoomHeight;
  if (event.button.y < y || event.button.y >= y + kZoomHeight) return false;
  const float plus = window_width() - kZoomRight - kZoomWidth;
  const float minus = plus - 2*kZoomGap - kZoomLabel - kZoomWidth;
  auto hit = [&](float x) { return event.button.x >= x && event.button.x < x + kZoomWidth; };
  const int direction = hit(plus) ? 1 : hit(minus) ? -1 : 0;
  if (!direction) return false;
  const int step = int(std::lround((g_ui_scale - kMinScale) / kScaleStep));
  impl_->pending_zoom = std::clamp(impl_->pending_zoom + direction, -step, kLastStep - step);
  impl_->held_zoom = direction;
  return true;
}

bool ControllerUi::PrepareZoom() {
  if (!impl_->pending_zoom) return false;
  const float next = std::clamp(std::round((g_ui_scale + impl_->pending_zoom * kScaleStep) * 100) / 100,
                                kMinScale, kMaxScale);
  impl_->pending_zoom = 0;
  if (next == g_ui_scale) return false;
  impl_->previous_scale = g_ui_scale;
  g_ui_scale = next;
  return true;
}

bool ControllerUi::UpdateWindow(SDL_Window* window) {
  if (impl_->previous_scale) {
    const bool success = ResizePanel(window, window_width(), window_height(), impl_->zoom_anchor);
    if (!success) g_ui_scale = impl_->previous_scale;
    impl_->previous_scale = 0;
    if (!success) return false;
    impl_->settings_dirty = true;
#ifndef _WIN32
    impl_->last_zoom = SDL_GetTicks();
#endif
  }
#ifndef _WIN32
  // Windows 的漫游目录可能在网络上，仅在退出时保存，避免阻塞下一次点击。
  if (impl_->settings_dirty && SDL_GetTicks() - impl_->last_zoom >= 500) {
    SaveUiSettings();
    impl_->settings_dirty = false;
  }
#endif
  return true;
}

int ControllerUi::window_width() const {
  return std::lround(S(kBaseW));
}

int ControllerUi::window_height() const {
  return std::lround(S(kBaseH));
}

void ControllerUi::Draw(GamepadState* state_ptr,
                        VirtualGamepadDevice* device_ptr) {
  GamepadState& state = *state_ptr;
  VirtualGamepadDevice& device = *device_ptr;
  UiMemory& ui = impl_->memory;

  const int step = std::clamp(int(std::lround((g_ui_scale - kMinScale) / kScaleStep)), 0, kLastStep);
#if IMGUI_VERSION_NUM >= 19200
  ImGui::PushFont(fonts[step], FontPixels(step));
#else
  ImGui::PushFont(fonts[step]);
#endif
  // SDL 已经是普通系统窗口；ImGui 只绘制客户区里的面板内容。
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
  ImGui::Begin("##main", nullptr,
               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
               ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
               ImGuiWindowFlags_NoBringToFrontOnFocus);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  // 抗锯齿过渡带使用逻辑坐标。高 DPI 下控制在一个物理像素内，
  // 只影响主面板的几何图形，绘制设置窗口前恢复原值。
  const auto fb = ImGui::GetIO().DisplayFramebufferScale;
  const float saved_fringe = draw->_FringeScale;
  draw->_FringeScale = std::min(saved_fringe, 1.f / std::max({1.f, fb.x, fb.y}));

  const ImVec2 win_mn(0.0f, 0.0f);
  const ImVec2 win_mx(S(kBaseW), S(kBaseH));
  DrawPanel(draw, win_mn, win_mx, kPanel, kHairline, S(10), S(1.0f));

  const ImVec2 cs_mn(S(14), S(14));
  const ImVec2 cs_mx(win_mx.x - S(14), S(14) + S(128));
  DrawConsole(draw, cs_mn, cs_mx, state, device, virtual_enabled());
  const bool editing = settings_open();
  if (editing) ImGui::BeginDisabled();

  const float band_y = S(168);
  DrawBumper("LB", ImVec2(S(20), band_y), ImVec2(S(176), S(26)),
             &state.lb, &ui.lb, ui.hold_mode);
  DrawBumper("RB", ImVec2(win_mx.x - S(20) - S(176), band_y),
             ImVec2(S(176), S(26)), &state.rb, &ui.rb, ui.hold_mode);
  const float trigger_h = std::max(14.f, S(22));
  const float trigger_y = band_y + S(43) - trigger_h/2;
  DrawTriggerBar("LT", {S(20), trigger_y}, {S(176), trigger_h}, &state.lt);
  DrawTriggerBar("RT", {win_mx.x - S(196), trigger_y}, {S(176), trigger_h}, &state.rt);

  const float toolbar_y = window_height() - kZoomBottom - kZoomHeight;
  {
    const float pill_h = std::max(16.f, S(22));
    const float pill_y = band_y + (S(26) - pill_h)/2;
    const float gap = S(8);
    const float w_back = std::max(46.f, S(60)), w_guide = std::max(48.f, S(72)), w_start = w_back;
    const float total = w_back + w_guide + w_start + gap * 2;
    const float cx0 = (win_mx.x - total) * 0.5f;
    DrawCenterButton("BACK", ImVec2(cx0, pill_y), ImVec2(w_back, pill_h),
                     &state.back, &ui.back, ui.hold_mode);
    DrawCenterButton("GUIDE", ImVec2(cx0 + w_back + gap, pill_y),
                     ImVec2(w_guide, pill_h),
                     &state.guide, &ui.guide, ui.hold_mode);
    DrawCenterButton("START",
                     ImVec2(cx0 + w_back + w_guide + gap * 2, pill_y),
                     ImVec2(w_start, pill_h),
                     &state.start, &ui.start, ui.hold_mode);
    const char* label = "SYSTEM";
    const ImVec2 text_size = ImGui::CalcTextSize(label);
    const float label_y = pill_y + pill_h + S(4);
    draw->AddText({win_mx.x * 0.5f - text_size.x * 0.5f, label_y}, kTextMicro, label);
    DrawNetworkConsole(draw, impl_->settings, win_mx.x/2, label_y + text_size.y, toolbar_y);
  }

  // 默认字体保持原大小，窄窗口按两排读数实际占用的高度给摇杆和方向键留白。
  const float line_h = ImGui::GetTextLineHeight();
  const float readout_h = S(12) + 2*line_h;
  const float stick_r = std::min(S(54), (toolbar_y - S(222) - 3*line_h - S(24) - 16)/4);
  const float left_x = S(190);
  const float right_x = win_mx.x - S(190);
  const float top_y = std::min(S(282), S(222) + stick_r + 6);
  const float bot_y = std::min(S(460), toolbar_y - 4 - readout_h - stick_r);
  const float pad_r = std::min(S(51), stick_r);
  const float pad_y = std::min(toolbar_y - 4 - line_h - S(10) - pad_r,
                               std::max(bot_y, top_y + stick_r + readout_h + 5 + pad_r));

  DrawStick("LEFT STICK", "LS", ImVec2(left_x, top_y), stick_r,
            &state.lx, &state.ly, &state.ls,
            &ui.left_stick, &ui.ls, ui.hold_mode);
  DrawStick("RIGHT STICK", "RS", ImVec2(right_x, bot_y), stick_r,
            &state.rx, &state.ry, &state.rs,
            &ui.right_stick, &ui.rs, ui.hold_mode);

  DrawDpad(ImVec2(left_x, pad_y), pad_r/1.5f,
           &state.dpad_up, &state.dpad_down,
           &state.dpad_left, &state.dpad_right,
           &ui.dpad_up, &ui.dpad_down,
           &ui.dpad_left, &ui.dpad_right, ui.hold_mode);

  DrawFaceButtons(ImVec2(right_x, top_y), stick_r * 20/54, stick_r * 32/54,
                  &state.a, &state.b, &state.x, &state.y,
                  &ui.a, &ui.b, &ui.x, &ui.y, ui.hold_mode);

  {
    // 用实际文字宽度留出内边距，避免窄窗口切换标签时工具栏跳动。
    const float button_h = kZoomHeight;
    const float gap = S(8);
    const float padding = S(12);
    const float reconnect_w = std::max(S(96), ImGui::CalcTextSize("Reconnect").x + padding);
    const float reset_w = std::max(S(64), ImGui::CalcTextSize("Reset").x + padding);
    const float indicator = std::max(6.f, S(9)) + std::max(4.f, S(7));
    const float hold_w = std::max(S(120), ImGui::CalcTextSize("Hold Mode").x + indicator + padding);
    float x = S(20);
    if (DrawToolbarButton("Reconnect", ImVec2(x, toolbar_y),
                          ImVec2(reconnect_w, button_h)) && virtual_enabled()) {
#ifdef _WIN32
      device.CreateWithSetup();
#else
      device.Create();
#endif
    }
    x += reconnect_w + gap;
    if (DrawToolbarButton("Reset", ImVec2(x, toolbar_y),
                          ImVec2(reset_w, button_h))) {
      ui = UiMemory{};
      ResetState(&state);
      if (device.ready()) device.SendState(state);
    }
    x += reset_w + gap;
    if (DrawToolbarToggle("Hold Mode", ImVec2(x, toolbar_y),
                          ImVec2(hold_w, button_h), &ui.hold_mode) &&
        !ui.hold_mode) {
      ReleaseHeldInputs(&ui, &state);
      if (device.ready()) device.SendState(state);
    }

    // 纯文字提示，与中央屏幕同轴，不占用鼠标点击区域。
    if (!editing) {
      const ImVec2 hint = ImGui::CalcTextSize("F8 Open Settings");
      const float hx = std::round((win_mx.x - hint.x) * 0.5f);
      const float hy = std::round(toolbar_y + (button_h - hint.y) * 0.5f);
      draw->AddText({hx, hy}, kAccent, "F8");
      draw->AddText({hx + ImGui::CalcTextSize("F8 ").x, hy}, kTextMute, "Open Settings");
    }

    const float zoom_y = toolbar_y;
    const float plus_x = window_width() - kZoomRight - kZoomWidth;
    const float scale_x = plus_x - kZoomGap - kZoomLabel;
    const ImVec2 size(kZoomWidth, kZoomHeight);
    DrawToolbarButton("-",
        ImVec2(scale_x - kZoomGap - kZoomWidth, zoom_y), size, impl_->held_zoom < 0);

    char scale_text[16];
    std::snprintf(scale_text, sizeof(scale_text), "%d%%",
                  static_cast<int>(std::lround(g_ui_scale * 100.0f)));
    draw->AddRectFilled(
        ImVec2(scale_x, zoom_y),
        ImVec2(scale_x + kZoomLabel, zoom_y + kZoomHeight), kPanelSink, S(7));
    draw->AddRect(
        ImVec2(scale_x, zoom_y),
        ImVec2(scale_x + kZoomLabel, zoom_y + kZoomHeight),
        kHairline, S(7), 0, S(1));
    CenterText(draw, {scale_x + kZoomLabel/2, zoom_y + kZoomHeight/2}, kTextMono, scale_text);

    DrawToolbarButton("+", ImVec2(plus_x, zoom_y), size, impl_->held_zoom > 0);
  }

  draw->_FringeScale = saved_fringe;
  if (editing) ImGui::EndDisabled();
  if (editing) {
    const bool was_enabled = virtual_enabled();
    impl_->settings.Draw();
    if (was_enabled && !virtual_enabled()) device.Destroy();
    if (!was_enabled && virtual_enabled()) {
#ifdef _WIN32
      device.CreateWithSetup();
#else
      device.Create();
#endif
    }
  }
  impl_->settings.Submit(state);
  ImGui::End();
  ImGui::PopFont();
}
