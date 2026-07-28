#pragma once

#include <memory>

struct SDL_Window;
struct GamepadState;
class VirtualGamepadDevice;

class ControllerUi {
 public:
  ControllerUi();
  ~ControllerUi();

  ControllerUi(const ControllerUi&) = delete;
  ControllerUi& operator=(const ControllerUi&) = delete;

  int window_width() const;
  int window_height() const;
  void Draw(SDL_Window* window, GamepadState* state,
            VirtualGamepadDevice* device);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
