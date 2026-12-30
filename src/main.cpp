#include "app_version.h"
#include "cli.h"
#include "controller_ui.h"
#include "virtual_gamepad.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"

#include <SDL.h>
#include <SDL_opengl.h>

#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <SDL_syswm.h>
#endif
#include <cstdio>
#include <cstdlib>

namespace {

#ifdef _WIN32
// 拦截整个窗口的鼠标激活请求，保留原始点击消息和标题栏操作。
LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                           UINT_PTR id, DWORD_PTR) {
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (msg == WM_WINDOWPOSCHANGING) {
    auto* pos = reinterpret_cast<WINDOWPOS*>(lp);
    pos->flags |= SWP_NOACTIVATE;
  }
  if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PanelProc, id);
  return DefSubclassProc(hwnd, msg, wp, lp);
}

HWND InstallPanelProc(SDL_Window* window) {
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
  if (!SetWindowSubclass(hwnd, PanelProc, 1, 0)) {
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
    ImGui::GetIO().AddMousePosEvent(static_cast<float>(pt.x), static_cast<float>(pt.y));
    return;
  }
  // 让 SDL 同步清除内部按键状态，随后由正常事件循环通知 ImGui。
  SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(pt.x, pt.y));
}
#endif

void ShowStartupError(const char* stage) {
  const char* error = SDL_GetError();
  std::fprintf(stderr, "%s: %s\n", stage, error);
#ifdef _WIN32
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, stage, error, nullptr);
#endif
}

void ConfigureOpenGl() {
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
}

void ConfigureImGui() {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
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
  // 在打开置顶窗口前完成安装，避免遮挡系统提示。
  VirtualGamepadDevice device;
  device.CreateWithSetup();
#else
  setenv("XDG_CACHE_HOME", "/tmp", 0);
#endif
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0) {
    ShowStartupError("SDL init");
    return 1;
  }

  ControllerUi controller_ui;
  ConfigureOpenGl();
  Uint32 window_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI;
#ifdef _WIN32
  SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
  window_flags |= SDL_WINDOW_HIDDEN;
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
  HWND panel = InstallPanelProc(window);
  if (!panel) {
    ShowStartupError("Window input");
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
#endif
  SDL_SetWindowAlwaysOnTop(
      window, options.always_on_top ? SDL_TRUE : SDL_FALSE);

  SDL_GLContext gl_context = SDL_GL_CreateContext(window);
  if (!gl_context) {
    ShowStartupError("GL");
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  SDL_GL_MakeCurrent(window, gl_context);
  SDL_GL_SetSwapInterval(1);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  ConfigureImGui();
  ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
  ImGui_ImplOpenGL3_Init("#version 130");

#ifndef _WIN32
  VirtualGamepadDevice device;
  device.Create();
#endif
  GamepadState state;

#ifdef _WIN32
  SDL_ShowWindow(window);
  int was_foreground = -1;
#endif
  bool done = false;
  while (!done) {
    controller_ui.UpdateWindow(window);
#ifdef _WIN32
    UpdateBackgroundDrag(window, panel);
#endif
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL2_ProcessEvent(&event);
      if (ShouldQuit(event)) done = true;
    }

#ifdef _WIN32
    // 标题仅反映本窗口是否处于前台，不读取其他应用的名称或输入。
    const int foreground = GetForegroundWindow() == panel;
    if (foreground != was_foreground) {
      SDL_SetWindowTitle(window, foreground
          ? "Virtual Gamepad " VIRTUAL_GAMEPAD_VERSION " [Active]"
          : "Virtual Gamepad " VIRTUAL_GAMEPAD_VERSION " [Background]");
      was_foreground = foreground;
    }
#endif
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    controller_ui.Draw(&state, &device);
    ImGui::Render();

    int drawable_width = 0;
    int drawable_height = 0;
    SDL_GL_GetDrawableSize(window, &drawable_width, &drawable_height);
    glViewport(0, 0, drawable_width, drawable_height);
    glClearColor(0.063f, 0.075f, 0.094f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(window);

    if (device.ready()) device.SendState(state);
  }

  device.Destroy();
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
  SDL_GL_DeleteContext(gl_context);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
