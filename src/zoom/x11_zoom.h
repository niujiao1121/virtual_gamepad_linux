#pragma once
#include <SDL.h>

#if defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
struct _XDisplay;

// 窗口移动后，SDL2 的鼠标缓存可能仍是移动前的客户区坐标。
class X11ZoomInput {
 public:
  explicit X11ZoomInput(SDL_Window* window);
  void Update(SDL_Event& event);

 private:
  unsigned long xid = 0;
  Uint32 window_id = 0;
  SDL_Point press{};
  bool have_press = false;
};

// 仅在 X11 缩放帧中持有临时窗口背景与 OpenGL 帧缓冲区。
class X11Zoom {
 public:
  X11Zoom(SDL_Window* window, int width, int height);
  ~X11Zoom();
  X11Zoom(const X11Zoom&) = delete;
  X11Zoom& operator=(const X11Zoom&) = delete;
  bool ready() const { return fbo != 0; }
  void Present(int width, int height) const;

 private:
  _XDisplay* display = nullptr;
  unsigned long xid = 0;
  unsigned int fbo = 0;
};
#endif

#if defined(VGP_HAVE_XSYNC) && defined(SDL_VIDEO_DRIVER_X11)
// 扩展同步计数器让合成器在窗口改变尺寸时继续显示完整的上一帧。
class X11FrameSync {
 public:
  void Init(SDL_Window* window);
  bool Event(const SDL_Event& event);
  void Begin();
  void End();

 private:
  _XDisplay* display = nullptr;
  unsigned long xid = 0, counter[2]{}, protocols = 0, request = 0, drawn = 0;
  unsigned long property = 0, decoration = 0;
  Uint32 decoration_serial = 0, started = 0;
  Uint64 serial = 0, pending = 0;
};
#endif
