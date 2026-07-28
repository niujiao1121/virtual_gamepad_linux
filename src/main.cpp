#include "cli.h"
#include "controller_ui.h"
#include "virtual_gamepad.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <cstdio>
#include <cstdlib>

namespace {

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
  CliOptions options;
  const int parse_result = ParseArguments(argc, argv, &options);
  if (parse_result != 0) {
    return parse_result > 0 ? 0 : 2;
  }

  setenv("XDG_CACHE_HOME", "/tmp", 0);
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0) {
    std::fprintf(stderr, "SDL init: %s\n", SDL_GetError());
    return 1;
  }

  ControllerUi controller_ui;
  ConfigureOpenGl();
  SDL_Window* window = SDL_CreateWindow(
      "virtual_gamepad_linux",
      SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      controller_ui.window_width(), controller_ui.window_height(),
      SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!window) {
    std::fprintf(stderr, "Window: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }
  SDL_SetWindowAlwaysOnTop(
      window, options.always_on_top ? SDL_TRUE : SDL_FALSE);

  SDL_GLContext gl_context = SDL_GL_CreateContext(window);
  if (!gl_context) {
    std::fprintf(stderr, "GL: %s\n", SDL_GetError());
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

  VirtualGamepadDevice device;
  device.Create();
  GamepadState state;

  bool done = false;
  while (!done) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL2_ProcessEvent(&event);
      if (ShouldQuit(event)) done = true;
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame(window);
    ImGui::NewFrame();
    controller_ui.Draw(window, &state, &device);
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
