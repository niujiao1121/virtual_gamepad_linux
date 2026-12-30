#include "zoom/x11_zoom.h"

#if defined(VGP_HAVE_X11) && defined(SDL_VIDEO_DRIVER_X11)
#define GL_GLEXT_PROTOTYPES
#include <SDL_opengl.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include <SDL_syswm.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <cstdlib>

X11ZoomInput::X11ZoomInput(SDL_Window* window) {
  SDL_SysWMinfo wm{};
  SDL_VERSION(&wm.version);
  if (!SDL_GetWindowWMInfo(window, &wm) || wm.subsystem != SDL_SYSWM_X11) return;
  xid = wm.info.x11.window;
  window_id = SDL_GetWindowID(window);
  SDL_EventState(SDL_SYSWMEVENT, SDL_ENABLE);
}

void X11ZoomInput::Update(SDL_Event& event) {
  if (!xid) return;
  // 用同一次原生按下的位置校正 SDL 事件，不额外触发点击。
  if (event.type == SDL_SYSWMEVENT) {
    const auto* msg = event.syswm.msg;
    if (!msg || msg->subsystem != SDL_SYSWM_X11) return;
    const auto& native = msg->msg.x11.event;
    if ((native.type == ButtonPress || native.type == ButtonRelease) &&
        native.xbutton.window == xid && native.xbutton.button == Button1) {
      have_press = native.type == ButtonPress;
      press = {native.xbutton.x, native.xbutton.y};
    }
  } else if (have_press && event.type == SDL_MOUSEBUTTONDOWN &&
             event.button.button == SDL_BUTTON_LEFT &&
             (event.button.windowID == window_id || !event.button.windowID)) {
    // 缩小后旧坐标可能超出窗口，SDL 将窗口编号置零。上面已核对原生窗口。
    event.button.x = press.x;
    event.button.y = press.y;
    have_press = false;
  }
}

// 窗口管理器调整尺寸时会先填充背景，直到驱动提交新的前缓冲区。
// 用目标尺寸的完整画面作为这段间隙的背景，避免旧控件错位和新增区域闪黑。
X11Zoom::X11Zoom(SDL_Window* window, int width, int height) {
  SDL_SysWMinfo wm{};
  SDL_VERSION(&wm.version);
  if (!SDL_GetWindowWMInfo(window, &wm) || wm.subsystem != SDL_SYSWM_X11) return;
  display = wm.info.x11.display;
  xid = wm.info.x11.window;
  XWindowAttributes attr{};
  if (!XGetWindowAttributes(display, xid, &attr) ||
      (attr.depth != 24 && attr.depth != 32) || attr.visual->red_mask != 0xff0000 ||
      attr.visual->green_mask != 0xff00 || attr.visual->blue_mask != 0xff) return;
  XImage* image = XCreateImage(display, attr.visual, attr.depth, ZPixmap, 0, nullptr,
                               width, height, 32, 0);
  if (!image) return;
  if (image->bits_per_pixel != 32 || image->byte_order != LSBFirst ||
      !(image->data = static_cast<char*>(std::malloc(image->bytes_per_line * height)))) {
    XDestroyImage(image);
    return;
  }

  GLuint color;
  glGenFramebuffers(1, &fbo);
  glGenRenderbuffers(1, &color);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glBindRenderbuffer(GL_RENDERBUFFER, color);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
  const bool ready = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  if (ready) {
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glReadPixels(0, 0, width, height, GL_BGRA, GL_UNSIGNED_BYTE, image->data);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glBindRenderbuffer(GL_RENDERBUFFER, 0);
  glDeleteRenderbuffers(1, &color);

  if (ready) {
    // OpenGL 从底行读出，X11 从顶行显示。
    const int stride = image->bytes_per_line;
    for (int row = 0; row < height / 2; ++row) {
      char* first = image->data + row * stride;
      std::swap_ranges(first, first + stride, image->data + (height - 1 - row) * stride);
    }
    const Pixmap pixmap = XCreatePixmap(display, xid, width, height, attr.depth);
    GC gc = XCreateGC(display, pixmap, 0, nullptr);
    XPutImage(display, pixmap, gc, image, 0, 0, 0, 0, width, height);
    XSetWindowBackgroundPixmap(display, xid, pixmap);
    XFreeGC(display, gc);
    XFreePixmap(display, pixmap);
  }
  XDestroyImage(image);
  if (!ready) {
    glDeleteFramebuffers(1, &fbo);
    fbo = 0;
  }
}

// 缩放完成后直接复用同一帧，避免重绘造成两次呈现的内容不同。
void X11Zoom::Present(int width, int height) const {
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
  glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
}

X11Zoom::~X11Zoom() {
  if (!fbo) return;
  XSetWindowBackgroundPixmap(display, xid, None);
  glDeleteFramebuffers(1, &fbo);
}
#endif

#if defined(VGP_HAVE_XSYNC) && defined(SDL_VIDEO_DRIVER_X11)
#include <X11/extensions/sync.h>
#include <vector>

static void SetCounter(Display* display, XSyncCounter id, Uint64 number) {
  XSyncValue value;
  XSyncIntsToValue(&value, Uint32(number), int(number >> 32));
  XSyncSetCounter(display, id, value);
}

void X11FrameSync::Init(SDL_Window* window) {
  SDL_SysWMinfo wm{};
  SDL_VERSION(&wm.version);
  if (!SDL_GetWindowWMInfo(window, &wm) || wm.subsystem != SDL_SYSWM_X11) return;
  display = wm.info.x11.display;
  xid = wm.info.x11.window;
  int major, minor;
  if (!XSyncInitialize(display, &major, &minor)) return;
  drawn = XInternAtom(display, "_NET_WM_FRAME_DRAWN", True);
  if (!drawn) return;
  protocols = XInternAtom(display, "WM_PROTOCOLS", False);
  request = XInternAtom(display, "_NET_WM_SYNC_REQUEST", False);
  Atom* existing = nullptr;
  int count = 0;
  if (!XGetWMProtocols(display, xid, &existing, &count)) return;
  std::vector<Atom> list(existing, existing + count);
  XFree(existing);
  if (std::find(list.begin(), list.end(), request) != list.end()) return;
  list.push_back(request);
  XSetWMProtocols(display, xid, list.data(), list.size());
  XSyncValue zero{};
  for (auto& id : counter) id = XSyncCreateCounter(display, zero);
  property = XInternAtom(display, "_NET_WM_SYNC_REQUEST_COUNTER", False);
  XChangeProperty(display, xid, property, XA_CARDINAL, 32, PropModeReplace,
                  reinterpret_cast<unsigned char*>(counter), 2);
}

bool X11FrameSync::Event(const SDL_Event& event) {
  if (!counter[1] || !event.syswm.msg || event.syswm.msg->subsystem != SDL_SYSWM_X11)
    return false;
  const auto& native = event.syswm.msg->msg.x11.event;
  if (native.type != ClientMessage || native.xclient.window != xid) return false;
  const auto& message = native.xclient;
  if (message.message_type == drawn)
    return serial && Uint32(message.data.l[0]) == Uint32(serial) &&
           Uint32(message.data.l[1]) == Uint32(serial >> 32);
  if (message.message_type != protocols || Atom(message.data.l[0]) != request) return false;
  // 兼容普通同步请求和扩展请求。窗口管理器给出的序号是下一帧的起点。
  const auto* data = message.data.l;
  const Uint64 value = (Uint64(Uint32(data[3])) << 32) | Uint32(data[2]);
  if (data[4]) {
    serial = (value + 1) & ~Uint64(1);
    SetCounter(display, counter[1], ++serial);
  } else {
    pending = value;
  }
  return false;
}

// 奇数表示重绘中，偶数表示可合成。只在缩放时更新，不阻塞主循环等待回执。
void X11FrameSync::Begin() {
  if (!counter[1]) return;
  if (!(serial & 1)) {
    SetCounter(display, counter[1], ++serial);
    started = SDL_GetTicks();
  }
  decoration = 0;
  // GNOME 单独绘制父窗口标题栏。只在它也提供扩展计数器时跟踪这次重绘。
  Window root, parent, *children = nullptr;
  unsigned count;
  if (!XQueryTree(display, xid, &root, &parent, &children, &count)) return;
  if (children) XFree(children);
  if (!parent || parent == root) return;
  Atom type;
  int format;
  unsigned long length, remaining;
  unsigned char* data = nullptr;
  if (XGetWindowProperty(display, parent, property, 0, 2, False, XA_CARDINAL,
                         &type, &format, &length, &remaining, &data) != Success) return;
  if (type == XA_CARDINAL && format == 32 && length == 2) {
    const auto id = reinterpret_cast<unsigned long*>(data)[1];
    XSyncValue value;
    if (id && XSyncQueryCounter(display, id, &value)) {
      decoration = id;
      decoration_serial = XSyncValueLow32(value);
    }
  }
  if (data) XFree(data);
}

void X11FrameSync::End() {
  if (!(serial & 1) && !pending) return;
  // 标题栏未完成时让主循环继续处理输入，最多推迟 32 毫秒再通知合成器。
  if (decoration && SDL_GetTicks() - started < 32) {
    XSyncValue value;
    if (XSyncQueryCounter(display, decoration, &value) &&
        (XSyncValueLow32(value) == decoration_serial || (XSyncValueLow32(value) & 1))) return;
  }
  decoration = 0;
  if (serial & 1) SetCounter(display, counter[1], ++serial);
  if (pending) SetCounter(display, counter[0], pending);
  pending = 0;
  XFlush(display);
}
#endif
