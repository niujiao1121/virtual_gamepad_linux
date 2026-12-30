#include <windows.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include "zoom/windows_resize.h"
#include <cstdio>

// 在真实 SDL 固定窗口上同时验证 Win32 外框、客户区与 SDL 缓存，不能只检查缩放算式。
int main() {
  SDL_SetMainReady();
  win_resize::EnableDpiScaling();
  if (SDL_Init(SDL_INIT_VIDEO)) return 1;
  auto* window = SDL_CreateWindow("Zoom test", 320, 240, 880, 580, SDL_WINDOW_HIDDEN);
  SDL_SysWMinfo info{};
  SDL_VERSION(&info.version);
  if (!window || !SDL_GetWindowWMInfo(window, &info)) {
    std::fprintf(stderr, "SDL window: %s\n", SDL_GetError());
    return 2;
  }
  HWND hwnd = info.info.win.window;
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
  SDL_ShowWindow(window);
  SDL_PumpEvents();
  RECT original{};
  GetWindowRect(hwnd, &original);
  const int dpi = win_resize::Dpi(hwnd);
  std::printf("Window DPI %d\n", dpi);
  ZoomAnchor anchor;
  int step = 20;
  for (int cycle = 0; cycle < 3; ++cycle) {
    for (int end : {26, 10, 20}) {
      while (step != end) {
        step += step < end ? 1 : -1;
        const int width = step*44, height = step*29;
        if (!win_resize::Resize(window, hwnd, width, height, anchor)) return 3;
        SDL_PumpEvents();
        RECT frame{}, client{};
        int w, h;
        SDL_GetWindowSize(window, &w, &h);
        if (!GetWindowRect(hwnd, &frame) || !GetClientRect(hwnd, &client) ||
            w != width || h != height || client.right != MulDiv(width,dpi,96) || client.bottom != MulDiv(height,dpi,96) ||
            frame.right != original.right || frame.bottom != original.bottom ||
            frame.right-frame.left != original.right-original.left + MulDiv(width,dpi,96)-MulDiv(880,dpi,96) ||
            frame.bottom-frame.top != original.bottom-original.top + MulDiv(height,dpi,96)-MulDiv(580,dpi,96)) {
          std::fprintf(stderr, "zoom %d%%: client %ldx%ld, SDL %dx%d, frame %ld,%ld,%ld,%ld\n",
                       step*5, client.right, client.bottom, w, h, frame.left, frame.top, frame.right, frame.bottom);
          return 4;
        }
      }
    }
  }
  SDL_DestroyWindow(window);
  SDL_Quit();
  std::puts("96 resizes passed: Win32 frame, client, SDL size and anchor");
}
