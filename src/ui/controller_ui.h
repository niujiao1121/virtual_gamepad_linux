#pragma once

#include <memory>

struct SDL_Window;
union SDL_Event;
struct GamepadState;
class VirtualGamepadDevice;

class ControllerUi {
 public:
  explicit ControllerUi(bool network_only = false);
  static void InitFonts(float density = 1.f);
  bool settings_open() const;
  bool virtual_enabled() const;
  void StopNetwork();
  void ToggleSettings(GamepadState* state);
  ~ControllerUi();

  ControllerUi(const ControllerUi&) = delete;
  ControllerUi& operator=(const ControllerUi&) = delete;

  int window_width() const;
  int window_height() const;
  bool HandleZoomEvent(const SDL_Event& event);
  bool PrepareZoom();
  bool UpdateWindow(SDL_Window* window);
  void Draw(GamepadState* state,
            VirtualGamepadDevice* device);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
