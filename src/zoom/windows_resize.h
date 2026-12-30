#pragma once

#include "zoom/zoom_anchor.h"
#include <SDL.h>
#include <windows.h>
#include <commctrl.h>

namespace win_resize {
// SDL 负责逻辑坐标和客户区像素的换算，Win32 的窗口位置仍使用物理像素。
inline void EnableDpiScaling() {
  SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
  SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");
}

inline int Dpi(HWND hwnd) {
  if (!SDL_GetHintBoolean(SDL_HINT_WINDOWS_DPI_SCALING, SDL_FALSE)) return 96;
  const UINT dpi = GetDpiForWindow(hwnd);
  return dpi ? static_cast<int>(dpi) : 96;
}

// SDL 在设置固定窗口尺寸时会标记本次调整为预期操作，直接调用 SetWindowPos
// 则可能被 WM_GETMINMAXINFO 限制为旧尺寸。在同一条消息中补上右下角定位。
inline LRESULT CALLBACK PositionDuringResize(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                            UINT_PTR id, DWORD_PTR data) {
  if (msg == WM_NCCALCSIZE && wp) {
    // 先让系统计算标题栏和边框。新帧提交前，保留的客户区像素也以右下角为锚点。
    auto* layout = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
    const RECT old_client = layout->rgrc[2];
    const auto result = DefSubclassProc(hwnd, msg, wp, lp);
    const RECT client = layout->rgrc[0];
    const LONG w = std::min(old_client.right - old_client.left, client.right - client.left);
    const LONG h = std::min(old_client.bottom - old_client.top, client.bottom - client.top);
    if (w <= 0 || h <= 0) return result;
    layout->rgrc[1] = {client.right - w, client.bottom - h, client.right, client.bottom};
    layout->rgrc[2] = {old_client.right - w, old_client.bottom - h, old_client.right, old_client.bottom};
    return WVR_VALIDRECTS;
  }
  if (msg == WM_WINDOWPOSCHANGING) {
    auto* change = reinterpret_cast<WINDOWPOS*>(lp);
    if (!(change->flags & SWP_NOSIZE)) {
      const auto& target = *reinterpret_cast<const ZoomAnchor::Point*>(data);
      change->x = target.x;
      change->y = target.y;
      change->flags = (change->flags & ~(SWP_NOMOVE | SWP_NOCOPYBITS)) |
                      SWP_NOACTIVATE | SWP_NOZORDER;
    }
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}

inline bool Resize(SDL_Window* window, HWND hwnd, int width, int height, ZoomAnchor& anchor) {
  RECT frame{}, client{};
  if (!GetWindowRect(hwnd, &frame) || !GetClientRect(hwnd, &client) || IsIconic(hwnd)) return false;
  MONITORINFO monitor{};
  monitor.cbSize = sizeof(monitor);
  if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
  int old_width, old_height;
  SDL_GetWindowSize(window, &old_width, &old_height);
  const int dpi = Dpi(hwnd);
  const int pixels_w = MulDiv(width, dpi, 96);
  const int pixels_h = MulDiv(height, dpi, 96);
  auto next = anchor;
  const auto target = next.Resize({frame.left, frame.top}, client.right, client.bottom,
                                   pixels_w, pixels_h, {monitor.rcWork.left, monitor.rcWork.top});

  // 此处和 SDL 的窗口过程在同一线程同步执行，只在这一轮缩放中修改位置。
  if (!SetWindowSubclass(hwnd, PositionDuringResize, 1, reinterpret_cast<DWORD_PTR>(&target)))
    return false;
  SDL_SetWindowSize(window, width, height);
  RemoveWindowSubclass(hwnd, PositionDuringResize, 1);

  RECT actual{};
  // 跨屏后 DPI 可能已经改变，分数缩放允许一像素的物理舍入差。
  const int new_dpi = Dpi(hwnd);
  int actual_w, actual_h;
  SDL_GetWindowSize(window, &actual_w, &actual_h);
  if (actual_w != width || actual_h != height || !GetClientRect(hwnd, &actual) ||
      std::abs(actual.right - MulDiv(width, new_dpi, 96)) > 1 ||
      std::abs(actual.bottom - MulDiv(height, new_dpi, 96)) > 1) {
    // SDL 可能先更新尺寸缓存，即使系统拒绝调整也要恢复到原有客户区。
    SDL_SetWindowSize(window, old_width, old_height);
    SetWindowPos(hwnd, nullptr, frame.left, frame.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
    return false;
  }
  if (GetWindowRect(hwnd, &frame)) next.last = {frame.left, frame.top};
  anchor = next;
  return true;
}
}  // namespace win_resize
