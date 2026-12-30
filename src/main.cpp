#include "app/app_version.h"
#include "app/cli.h"
#ifdef VGP_ZOOM_TEST
#include "zoom.h"
#endif
#include "ui/controller_ui.h"
#include "gamepad/virtual_gamepad.h"

#include "imgui.h"
#ifdef _WIN32
#include "imgui_impl_sdlrenderer2.h"
#else
#include "imgui_impl_opengl3.h"
#include <SDL_opengl.h>
#include "zoom/x11_zoom.h"
#endif
#include "imgui_impl_sdl2.h"

#include <SDL.h>

#ifdef _WIN32
#include <windows.h>
#include <filesystem>
#include <memory>
#include "zoom/zoom_log.h"
#include <commctrl.h>
#include <SDL_syswm.h>
#include "zoom/windows_resize.h"
#include <vector>
#endif
#include <cstdio>
#include <cstdlib>

namespace {

#ifdef _WIN32
// 标题栏允许显式激活，手柄客户区保持后台输入，设置层可正常聚焦。
LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                           UINT_PTR id, DWORD_PTR data) {
  if (msg == WM_MOUSEACTIVATE) {
    const auto* ui = reinterpret_cast<const ControllerUi*>(data);
    if (LOWORD(lp) == HTCAPTION || ui->settings_open()) return MA_ACTIVATE;
    return MA_NOACTIVATE;
  }
  // WS_EX_NOACTIVATE 下用明确的标题栏点击请求焦点，绝不在普通面板点击时调用。
  if (msg == WM_NCLBUTTONDOWN && wp == HTCAPTION && GetForegroundWindow() != hwnd)
    SetForegroundWindow(hwnd);
  if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PanelProc, id);
  return DefSubclassProc(hwnd, msg, wp, lp);
}

HWND InstallPanelProc(SDL_Window* window, ControllerUi& ui) {
  SDL_SysWMinfo info{};
  SDL_VERSION(&info.version);
  if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS)
    return nullptr;
  HWND hwnd = info.info.win.window;
  // 在首次显示前设置系统级不激活样式，保留任务栏入口以便最小化后恢复。
  const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  SetLastError(ERROR_SUCCESS);
  if (!SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style | WS_EX_NOACTIVATE | WS_EX_APPWINDOW)
      && GetLastError() != ERROR_SUCCESS) {
    SDL_SetError("Cannot set window style (Win32 error %lu)", GetLastError());
    return nullptr;
  }
  if (!SetWindowSubclass(hwnd, PanelProc, 1, reinterpret_cast<DWORD_PTR>(&ui))) {
    SDL_SetError("Cannot install mouse handler (Win32 error %lu)", GetLastError());
    return nullptr;
  }
  if (!SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                    SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER)
      || !(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
    SDL_SetError("Cannot apply non-activating window style");
    return nullptr;
  }
  return hwnd;
}

// 后台窗口无法依赖 SDL 捕获窗口外的松键。只跟踪在本面板按下的左键，
// 不把其他应用中的点击转发给手柄。
void UpdateBackgroundDrag(SDL_Window* window, HWND hwnd) {
  if (SDL_GetKeyboardFocus() == window || !(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK))
    return;
  POINT pt{};
  const int key = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
  const bool held = (GetAsyncKeyState(key) & 0x8000) != 0;
  if (GetCursorPos(&pt) && ScreenToClient(hwnd, &pt) && held) {
    const float scale = 96.f / win_resize::Dpi(hwnd);
    ImGui::GetIO().AddMousePosEvent(pt.x * scale, pt.y * scale);
    return;
  }
  // 让 SDL 同步清除内部按键状态，随后由正常事件循环通知 ImGui。
  SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(pt.x, pt.y));
}
#endif

void ShowStartupError(const char* stage) {
  const char* error = SDL_GetError();
  std::fprintf(stderr, "%s: %s\n", stage, error);
#if defined(_WIN32) && !defined(VGP_ZOOM_TEST)
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, stage, error, nullptr);
#endif
}

#ifdef _WIN32
// 窗口调整时避免 WGL 重新分配前后缓冲区。在不支持 D3D11 的会话中使用软件绘制。
SDL_Renderer* CreatePanelRenderer(SDL_Window* window) {
  for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i) {
    SDL_RendererInfo info{};
    if (SDL_GetRenderDriverInfo(i, &info) == 0 && SDL_strcmp(info.name, "direct3d11") == 0) {
      if (auto* renderer = SDL_CreateRenderer(window, i, 0))
        return renderer;
    }
  }
  return SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
}
#else
void ConfigureOpenGl() {
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
}

// 字形栅格化时已有抗锯齿，避免小字号在非整数位置再次被线性过滤。
void ConfigureFontSampling() {
  auto* atlas = ImGui::GetIO().Fonts;
#if IMGUI_VERSION_NUM >= 19200
  auto* texture = atlas->TexData;
  if (!texture || texture->Status != ImTextureStatus_WantCreate) return;
  ImGui_ImplOpenGL3_UpdateTexture(texture);
  const GLuint id = static_cast<GLuint>(texture->GetTexID());
#else
  // 旧版后端在首次 NewFrame 时创建固定字体纹理。
  if (ImGui::GetFrameCount() != 1) return;
  const GLuint id = (GLuint)(intptr_t)atlas->TexID;
#endif
  GLint previous = 0;
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
  glBindTexture(GL_TEXTURE_2D, id);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glBindTexture(GL_TEXTURE_2D, previous);
}
#endif

void ConfigureImGui(float density = 1.f) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ControllerUi::InitFonts(density);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
#ifdef VGP_ZOOM_TEST
  // 测试只注入 SDL 缩放点击，避免桌面鼠标恰好悬停在按钮上改变对照帧。
  io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
#endif

  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
  // 纹理线条依赖双线性过滤，改用几何抗锯齿绘制轮廓。
  style.AntiAliasedLinesUseTex = false;
  style.WindowRounding = 0;
  style.FrameRounding = 6;
  style.GrabRounding = 4;
  style.ChildRounding = 0;
  style.ScrollbarSize = 0;
  style.WindowPadding = ImVec2(0, 0);
  style.WindowBorderSize = 0;
  style.Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
}

bool ShouldQuit(const SDL_Event& event) {
  if (event.type == SDL_QUIT) return true;
  if (event.type == SDL_WINDOWEVENT &&
      event.window.event == SDL_WINDOWEVENT_CLOSE) {
    return true;
  }
  if (event.type != SDL_KEYDOWN) return false;
  if (event.key.keysym.sym == SDLK_ESCAPE) return true;
  return event.key.keysym.sym == SDLK_q &&
         (SDL_GetModState() & KMOD_CTRL) != 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  // GUI 子系统不创建控制台。带参数从终端启动时保留帮助和版本输出。
  if (argc > 1 && AttachConsole(ATTACH_PARENT_PROCESS)) {
    if (_fileno(stdout) < 0) std::freopen("CONOUT$", "w", stdout);
    if (_fileno(stderr) < 0) std::freopen("CONOUT$", "w", stderr);
  }
#endif
  CliOptions options;
  const int parse_result = ParseArguments(argc, argv, &options);
  if (parse_result != 0) {
    return parse_result > 0 ? 0 : 2;
  }

#ifdef _WIN32
  SDL_SetMainReady();
  win_resize::EnableDpiScaling();
#else
  setenv("XDG_CACHE_HOME", "/tmp", 0);
#endif
#ifdef VGP_ZOOM_TEST
  options.network_only = true;
  zoom_test::Setup();
#endif
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
    ShowStartupError("SDL init");
    return 1;
  }

  ControllerUi controller_ui(options.network_only);
  VirtualGamepadDevice device;
#ifdef _WIN32
  if (controller_ui.virtual_enabled()) device.CreateWithSetup();
#else
  if (controller_ui.virtual_enabled()) device.Create();
#endif
#ifdef _WIN32
  SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
  Uint32 window_flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_ALLOW_HIGHDPI;
#else
  ConfigureOpenGl();
  Uint32 window_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI;
#if defined(VGP_HAVE_XSYNC) && defined(SDL_VIDEO_DRIVER_X11)
  if (SDL_strcmp(SDL_GetCurrentVideoDriver(), "x11") == 0) window_flags |= SDL_WINDOW_HIDDEN;
#endif
#endif
  SDL_Window* window = SDL_CreateWindow(
#ifdef _WIN32
      "Virtual Gamepad",
#else
      "virtual_gamepad_linux",
#endif
      SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      controller_ui.window_width(), controller_ui.window_height(),
      window_flags);
  if (!window) {
    ShowStartupError("Window");
    SDL_Quit();
    return 1;
  }
#ifdef _WIN32
  HWND panel = InstallPanelProc(window, controller_ui);
  if (!panel) {
    ShowStartupError("Window input");
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
#endif
#if defined(VGP_HAVE_XSYNC) && defined(SDL_VIDEO_DRIVER_X11)
  X11FrameSync frame_sync;
  if (window_flags & SDL_WINDOW_HIDDEN) {
    frame_sync.Init(window);
    SDL_ShowWindow(window);
  }
#endif
  SDL_SetWindowAlwaysOnTop(
      window, options.always_on_top ? SDL_TRUE : SDL_FALSE);

#ifdef _WIN32
  SDL_Renderer* renderer = CreatePanelRenderer(window);
  if (!renderer) {
    ShowStartupError("Renderer");
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  int font_dpi = win_resize::Dpi(panel);
  ConfigureImGui(font_dpi / 96.f);
  ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer2_Init(renderer);
#else
  SDL_GLContext gl_context = SDL_GL_CreateContext(window);
  if (!gl_context) {
    ShowStartupError("GL");
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  SDL_GL_MakeCurrent(window, gl_context);
  // X11 调整窗口后，驱动可能在交换缓冲区时长时间阻塞事件处理。
  const bool x11 = SDL_strcmp(SDL_GetCurrentVideoDriver(), "x11") == 0;
  SDL_GL_SetSwapInterval(x11 ? 0 : 1);
#if defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
  X11ZoomInput zoom_input(window);
#endif
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  ConfigureImGui();
  ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
  ImGui_ImplOpenGL3_Init("#version 130");
#endif
  GamepadState state;

#ifdef _WIN32
  SDL_ShowWindow(window);
  int was_foreground = -1;
  // 只在内存中记录缩放和附近的慢帧，退出时一次写入。
  SDL_RendererInfo info{};
  SDL_GetRendererInfo(renderer, &info);
  ZoomLog trace;
  Uint32 last_zoom = 0;
  SDL_Point client_shift{};
  std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> target(nullptr, SDL_DestroyTexture);
  std::vector<Uint32> preview;
  constexpr Uint32 frame_interval = 8;
#else
  const Uint32 frame_interval = x11 ? 8 : 0;
#endif
  bool done = false;
  while (!done) {
    const Uint32 frame_start = SDL_GetTicks();
#ifdef _WIN32
    Uint32 click = 0;
    UpdateBackgroundDrag(window, panel);
#endif
#ifdef VGP_ZOOM_TEST
    zoom_test::Tick(window);
#endif
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
#if defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
      zoom_input.Update(event);
      if (event.type == SDL_SYSWMEVENT) {
#ifdef VGP_HAVE_XSYNC
#ifdef VGP_ZOOM_TEST
        if (frame_sync.Event(event)) zoom_test::Drawn(window);
#else
        frame_sync.Event(event);
#endif
#endif
        continue;
      }
#endif
      if (event.type == SDL_KEYDOWN &&
          (event.key.keysym.sym == SDLK_F8 || event.key.keysym.sym == SDLK_ESCAPE)) {
        if (event.key.repeat || event.key.windowID != SDL_GetWindowID(window) ||
            SDL_GetKeyboardFocus() != window) continue;
        if (event.key.keysym.sym == SDLK_F8 || controller_ui.settings_open()) {
          controller_ui.ToggleSettings(&state);
          continue;
        }
      }
#ifdef _WIN32
      if (event.type == SDL_RENDER_DEVICE_RESET) {
        target.reset();
        ImGui_ImplSDLRenderer2_DestroyFontsTexture();
      }
      // 缩放期间排队的鼠标按下可能仍使用旧客户区坐标。仅在下一轮事件中，
      // 且偏差正好等于窗口位移时，才将该事件换算到新客户区。
      if ((client_shift.x || client_shift.y) && event.type == SDL_MOUSEBUTTONDOWN &&
          event.button.button == SDL_BUTTON_LEFT &&
          (!event.button.windowID || event.button.windowID == SDL_GetWindowID(window))) {
        POINT cursor{};
        if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == panel && ScreenToClient(panel, &cursor)) {
          const int x = event.button.x + client_shift.x, y = event.button.y + client_shift.y;
          if (std::abs(x - MulDiv(cursor.x, 96, font_dpi)) <= 1 &&
              std::abs(y - MulDiv(cursor.y, 96, font_dpi)) <= 1) {
            event.button.x = x;
            event.button.y = y;
          }
        }
      }
#endif
      if (controller_ui.HandleZoomEvent(event)) {
#ifdef _WIN32
        if (event.type == SDL_MOUSEBUTTONDOWN) {
          if (!click) click = event.button.timestamp;
          last_zoom = SDL_GetTicks();
        }
#endif
        continue;
      }
      ImGui_ImplSDL2_ProcessEvent(&event);
      if (ShouldQuit(event)) done = true;
    }
#ifdef _WIN32
    client_shift = {};
    const Uint32 events_done = SDL_GetTicks();
    const bool zoom = controller_ui.PrepareZoom();
    // 跨显示器时重建字形纹理，保持逻辑字号与命中区域不变。
    const int dpi = win_resize::Dpi(panel);
    if (dpi != font_dpi) {
      ImGui_ImplSDLRenderer2_DestroyFontsTexture();
      ImGui::GetIO().Fonts->Clear();
      ControllerUi::InitFonts(dpi / 96.f);
      font_dpi = dpi;
    }
    // 标题仅反映本窗口是否处于前台，不读取其他应用的名称或输入。
    const int foreground = GetForegroundWindow() == panel;
    if (foreground != was_foreground) {
      SDL_SetWindowTitle(window, foreground
          ? "Virtual Gamepad " VIRTUAL_GAMEPAD_VERSION " [Active]"
          : "Virtual Gamepad " VIRTUAL_GAMEPAD_VERSION " [Background]");
      was_foreground = foreground;
    }
    // SDL 后端创建纹理时默认开启线性过滤，跨屏或设备重置后也要重新设置。
    auto* atlas = ImGui::GetIO().Fonts;
    const bool creating_font = !atlas->TexID;
    ImGui_ImplSDLRenderer2_NewFrame();
    if (creating_font && atlas->TexID)
      SDL_SetTextureScaleMode(static_cast<SDL_Texture*>(atlas->TexID), SDL_ScaleModeNearest);
#else
#if defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
    const bool stage = controller_ui.PrepareZoom() && x11;
#else
    controller_ui.PrepareZoom();
    const bool stage = false;
#endif
    if (!stage && !controller_ui.UpdateWindow(window)) continue;
    ImGui_ImplOpenGL3_NewFrame();
#endif
    ImGui_ImplSDL2_NewFrame();
#ifdef _WIN32
    // 在旧窗口仍然可见时完成目标布局，避免新客户区先显示一帧旧尺寸的控件。
    SDL_Rect pixels{};
    if (zoom) {
      auto& io = ImGui::GetIO();
      const int w = controller_ui.window_width(), h = controller_ui.window_height();
      io.DisplaySize = {float(w), float(h)};
      pixels = {0, 0, MulDiv(w, dpi, 96), MulDiv(h, dpi, 96)};
      io.DisplayFramebufferScale = {float(pixels.w) / w, float(pixels.h) / h};
    }
#else
    if (stage)
      ImGui::GetIO().DisplaySize = {float(controller_ui.window_width()), float(controller_ui.window_height())};
#endif
    ImGui::NewFrame();
    controller_ui.Draw(&state, &device);
    ImGui::Render();

#ifdef _WIN32
    const auto draw_panel = [&] {
      const auto scale = ImGui::GetIO().DisplayFramebufferScale;
      SDL_RenderSetScale(renderer, scale.x, scale.y);
      SDL_SetRenderDrawColor(renderer, 16, 19, 24, 255);
      SDL_RenderClear(renderer);
      ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
    };
    // 先把目标面板完整画到纹理，改变窗口后只需要一次等尺寸复制。
    if (target && !zoom && SDL_GetTicks() - last_zoom > 1500) {
      target.reset();
      std::vector<Uint32>().swap(preview);
    }
    preview.clear();
    bool staged = false;
    if (zoom && SDL_RenderTargetSupported(renderer)) {
      // 快速连点时复用同一块纹理，目标尺寸超过容量才重新分配。
      int tw = 0, th = 0;
      if (target) SDL_QueryTexture(target.get(), nullptr, nullptr, &tw, &th);
      if (tw < pixels.w || th < pixels.h) {
        target.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                       pixels.w, pixels.h));
      }
      if (target && SDL_SetRenderTarget(renderer, target.get()) == 0) {
        draw_panel();
        // 读回物理像素前先恢复完整视口，避免分数 DPI 下末行被裁掉。
        SDL_RenderSetScale(renderer, 1.f, 1.f);
        SDL_RenderSetViewport(renderer, nullptr);
        preview.resize(pixels.w * pixels.h);
        if (SDL_RenderReadPixels(renderer, &pixels, SDL_PIXELFORMAT_ARGB8888,
                                 preview.data(), pixels.w * 4) != 0)
          preview.clear();
        if (SDL_SetRenderTarget(renderer, nullptr) != 0) {
          ShowStartupError("Restore window render target");
          break;
        }
        staged = true;
      }
    }
    const Uint32 resize_start = SDL_GetTicks();
    POINT before{}, after{};
    const bool moving = zoom && ClientToScreen(panel, &before);
    const bool resized = !zoom || controller_ui.UpdateWindow(window);
    if (moving && resized && ClientToScreen(panel, &after)) {
      client_shift = {MulDiv(before.x - after.x, 96, dpi), MulDiv(before.y - after.y, 96, dpi)};
    }
    const Uint32 resize_done = SDL_GetTicks();
    // 调整失败或跨屏切换 DPI 后，下一帧用实际窗口重新布局。
    if (!resized || (zoom && win_resize::Dpi(panel) != dpi)) {
      trace.Record(resized, events_done - frame_start, click ? events_done - click : 0,
                   resize_done - resize_start, resize_start - events_done, 0, 0, font_dpi);
      continue;
    }
    // D3D 交换链重建时，先用目标帧填充新的客户区，避免露出旧画面和黑边。
    if (!preview.empty()) {
      BITMAPINFO bitmap{};
      bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bitmap.bmiHeader.biWidth = pixels.w;
      bitmap.bmiHeader.biHeight = -pixels.h;
      bitmap.bmiHeader.biPlanes = 1;
      bitmap.bmiHeader.biBitCount = 32;
      if (HDC dc = GetDC(panel)) {
        SetDIBitsToDevice(dc, 0, 0, pixels.w, pixels.h, 0, 0, 0, pixels.h,
                          preview.data(), &bitmap, DIB_RGB_COLORS);
        ReleaseDC(panel, dc);
      }
    }
#ifdef VGP_ZOOM_TEST
    if (zoom) zoom_test::Resized(window);
#endif
    if (staged) {
      SDL_RenderSetScale(renderer, 1.f, 1.f);
      SDL_RenderSetViewport(renderer, nullptr);
      staged = SDL_RenderCopy(renderer, target.get(), &pixels, &pixels) == 0;
    }
    if (!staged) draw_panel();
    const Uint32 draw_done = SDL_GetTicks();
    SDL_RenderPresent(renderer);
    const Uint32 swap_done = SDL_GetTicks();
#else
    ConfigureFontSampling();
    glClearColor(0.063f, 0.075f, 0.094f, 1.0f);
#if defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
    bool staged = false;
    if (stage) {
      const int w = controller_ui.window_width(), h = controller_ui.window_height();
      X11Zoom preview(window, w, h);
#ifdef VGP_HAVE_XSYNC
      frame_sync.Begin();
#endif
      if (!controller_ui.UpdateWindow(window)) {
#ifdef VGP_HAVE_XSYNC
        frame_sync.End();
#endif
        continue;
      }
#ifdef VGP_ZOOM_TEST
      zoom_test::Resized(window);
#endif
      int width, height;
      SDL_GL_GetDrawableSize(window, &width, &height);
      staged = preview.ready() && width == w && height == h;
      if (staged) preview.Present(w, h);
    }
    if (!staged)
#endif
    {
      int width, height;
      SDL_GL_GetDrawableSize(window, &width, &height);
      glViewport(0, 0, width, height);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
    SDL_GL_SwapWindow(window);
#if defined(VGP_HAVE_XSYNC) && defined(SDL_VIDEO_DRIVER_X11)
    frame_sync.End();
#endif
#endif

#ifdef VGP_ZOOM_TEST
    if (zoom_test::Presented(window)) done = true;
#endif
    if (device.ready()) device.SendState(state);
    const Uint32 end = SDL_GetTicks();
    const Uint32 elapsed = end - frame_start;
#ifdef _WIN32
    if (click || (last_zoom && frame_start - last_zoom < 1500 && elapsed >= 50)) {
      trace.Record(resized, events_done - frame_start, click ? events_done - click : 0,
                   resize_done - resize_start, (resize_start - events_done) + (draw_done - resize_done),
                   swap_done - draw_done, end - swap_done, font_dpi);
    }
#endif
    // 不依赖垂直同步的后端限制空闲刷新率，输入事件能提前唤醒主循环。
    if (elapsed < frame_interval) SDL_WaitEventTimeout(nullptr, frame_interval - elapsed);
  }

#if defined(_WIN32) && !defined(VGP_ZOOM_TEST)
  if (!trace.empty()) {
    if (auto* dir = SDL_GetPrefPath("", "virtual-gamepad")) {
      trace.Save(std::filesystem::u8path(dir) / "zoom.log", info.name);
      SDL_free(dir);
    }
  }
#endif
  controller_ui.StopNetwork();
  device.Destroy();
#ifdef _WIN32
  target.reset();
  ImGui_ImplSDLRenderer2_Shutdown();
#else
  ImGui_ImplOpenGL3_Shutdown();
#endif
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
#ifdef _WIN32
  SDL_DestroyRenderer(renderer);
#else
  SDL_GL_DeleteContext(gl_context);
#endif
  SDL_DestroyWindow(window);
  SDL_Quit();
#ifdef VGP_ZOOM_TEST
  return zoom_test::Result();
#else
  return 0;
#endif
}
