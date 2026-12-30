#include "zoom.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <SDL.h>
#include <SDL_syswm.h>
#ifdef _WIN32
#include "zoom/windows_resize.h"
#else
#include <X11/Xutil.h>
#endif

namespace zoom_test {
namespace {
namespace fs = std::filesystem;
constexpr int steps = 32;
fs::path config;
int step_index = 0, level = 20, flashes = 0;
double next_click, start, previous, longest_gap = 0;
constexpr double p95_limit = 1000.0 / 30, stall_limit = 100;
bool record = false;
bool pending = false, resized = false, submitted = false;
std::vector<double> times, display_times;

void Cleanup() {
  std::error_code error;
  if (!config.empty()) fs::remove_all(config, error);
}

double Now() {
  return 1000.0 * SDL_GetPerformanceCounter() / SDL_GetPerformanceFrequency();
}

[[noreturn]] void Fail(const char* reason) {
  std::fprintf(stderr, "zoom %d%% step %d: %s (%s)\n", level*5, step_index+1, reason, SDL_GetError());
  std::exit(1);
}

struct Frame {
  int w = 0, h = 0;
  std::vector<Uint32> pixels;
  void Save(const char* name) {
    auto* surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels.data(), w, h, 32, w*4, SDL_PIXELFORMAT_RGB888);
    if (!surface || SDL_SaveBMP(surface, name)) Fail("cannot save screenshot");
    SDL_FreeSurface(surface);
  }
};
Frame transition, first, middle, drawn;
int confirmations = 0;
bool compositor = false;

// 读取测试窗口，合成器确认后包含标题栏。读取后缓冲区会漏掉改尺寸到提交之间的黑边。
Frame Capture(SDL_Window* window, bool decorated = false) {
  SDL_SysWMinfo wm{};
  SDL_VERSION(&wm.version);
  if (!SDL_GetWindowWMInfo(window, &wm)) Fail("missing window handle");
  Frame image;
#ifdef _WIN32
  HWND hwnd = wm.info.win.window;
  RECT rect{};
  if (!GetClientRect(hwnd, &rect)) Fail("GetClientRect");
  const int dpi = win_resize::Dpi(hwnd);
  image.w = rect.right;
  image.h = rect.bottom;
  if (std::abs(image.w - MulDiv(level*44,dpi,96)) > 1 ||
      std::abs(image.h - MulDiv(level*29,dpi,96)) > 1) Fail("incorrect client size");
  HDC dc = GetDC(hwnd), mem = CreateCompatibleDC(dc);
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = image.w;
  info.bmiHeader.biHeight = -image.h;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  void* bytes = nullptr;
  auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bytes, nullptr, 0);
  if (!bitmap) Fail("CreateDIBSection");
  auto old = SelectObject(mem, bitmap);
  if (!BitBlt(mem,0,0,image.w,image.h,dc,0,0,SRCCOPY)) Fail("BitBlt");
  GdiFlush();
  auto* data = static_cast<Uint32*>(bytes);
  image.pixels.assign(data, data + image.w*image.h);
  SelectObject(mem, old);
  DeleteObject(bitmap);
  DeleteDC(mem);
  ReleaseDC(hwnd, dc);
#else
  if (wm.subsystem != SDL_SYSWM_X11) Fail("requires X11");
  auto* display = wm.info.x11.display;
  auto xid = wm.info.x11.window;
  XWindowAttributes attr{};
  if (!XGetWindowAttributes(display, xid, &attr)) Fail("XGetWindowAttributes");
  image.w = attr.width;
  image.h = attr.height;
  if (image.w != level*44 || image.h != level*29) Fail("incorrect client size");
  int x0 = 0, y0 = 0;
  if (decorated) {
    // 合成器确认绘制后，再取标题栏和客户区。禁止从根窗口抓取桌面。
    Window root, parent, child, *children = nullptr;
    unsigned count;
    int top = 0;
    SDL_GetWindowBordersSize(window, &top, nullptr, nullptr, nullptr);
    if (!XQueryTree(display, xid, &root, &parent, &children, &count)) Fail("XQueryTree");
    if (children) XFree(children);
    if (top > 0 && parent != root && parent != None) {
      if (!XTranslateCoordinates(display, xid, parent, 0, -top, &x0, &y0, &child) ||
          !XGetWindowAttributes(display, parent, &attr) || x0 < 0 || y0 < 0 ||
          x0 + image.w > attr.width || y0 + image.h + top > attr.height) Fail("frame geometry mismatch");
      xid = parent;
      image.h += top;
    }
  }
  auto* x = XGetImage(display, xid, x0, y0, image.w, image.h, AllPlanes, ZPixmap);
  if (!x || x->bits_per_pixel != 32) Fail("XGetImage");
  image.pixels.reserve(image.w * image.h);
  for (int row = 0; row < image.h; ++row) {
    auto* data = reinterpret_cast<Uint32*>(x->data + row*x->bytes_per_line);
    image.pixels.insert(image.pixels.end(), data, data + image.w);
  }
  XDestroyImage(x);
#endif
  return image;
}

// 忽略透明通道和少量抗锯齿、悬停像素。单独检查纯黑区域和空白画面，
// 避免连续三次捕获同一张空白图时误判为通过。
bool Broken(const Frame& frame, const Frame& stable) {
  if (frame.w != stable.w || frame.h != stable.h) return true;
  size_t changed = 0, black = 0, detail = 0;
  for (size_t i = 0; i < frame.pixels.size(); ++i) {
    const auto color = frame.pixels[i] & 0xffffff;
    if (!color) ++black;
    if ((color & 0x808080) != 0) ++detail;
    if (color != (stable.pixels[i] & 0xffffff)) ++changed;
  }
  return black > frame.pixels.size()/1000 || detail < 200 || changed > frame.pixels.size()/200;
}
}  // namespace

void Setup() {
#ifndef _WIN32
  if (!std::getenv("DISPLAY") || !*std::getenv("DISPLAY")) {
    std::puts("No X11 display. Run under xvfb-run or on an X11 desktop.");
    std::exit(77);
  }
  SDL_setenv("SDL_VIDEODRIVER","x11",1);
#endif
  record = std::getenv("VGP_ZOOM_FRAMES") != nullptr;
  if (record) fs::create_directories("frames");
  const auto dir = fs::temp_directory_path() / ("vgp-zoom-" + std::to_string(SDL_GetPerformanceCounter()));
  if (!fs::create_directory(dir)) Fail("cannot isolate configuration");
  config = dir;
  std::atexit(Cleanup);
  next_click = 0;
}

fs::path Config() { return config / "settings.conf"; }

#ifndef _WIN32
// 仅向测试窗口发事件，不移动系统指针。同方向连点时保持屏幕坐标固定，
// 不补发鼠标移动，让 SDL2 旧坐标导致的漏点能够复现。
static XEvent button{};
static double release_at = 0;
static void SendButton(bool down) {
  auto& b = button.xbutton;
  b.type = down ? ButtonPress : ButtonRelease;
  b.state = down ? 0 : Button1Mask;
  if (!XSendEvent(b.display, b.window, False, down ? ButtonPressMask : ButtonReleaseMask,
                  &button)) Fail("cannot send X11 click");
  XFlush(b.display);
}

static void Press(SDL_Window* window, int x, int y, bool move) {
  SDL_SysWMinfo wm{};
  SDL_VERSION(&wm.version);
  if (!SDL_GetWindowWMInfo(window, &wm) || wm.subsystem != SDL_SYSWM_X11) Fail("requires X11");
  auto& b = button.xbutton;
  b.display = wm.info.x11.display;
  b.window = wm.info.x11.window;
  b.root = DefaultRootWindow(b.display);
  b.button = Button1;
  b.same_screen = True;
  Window child;
  int left, top;
  if (!XTranslateCoordinates(b.display, b.window, b.root, 0, 0, &left, &top, &child))
    Fail("cannot locate test window");
  if (move) {
    b.x_root = left + x;
    b.y_root = top + y;
    XEvent motion{};
    auto& m = motion.xmotion;
    m.type = MotionNotify;
    m.display = b.display;
    m.window = b.window;
    m.root = b.root;
    m.x = x;
    m.y = y;
    m.x_root = b.x_root;
    m.y_root = b.y_root;
    m.same_screen = True;
    XSendEvent(b.display, b.window, False, PointerMotionMask, &motion);
  }
  b.x = b.x_root - left;
  b.y = b.y_root - top;
  SendButton(true);
  release_at = Now() + 25;
}
#endif

// 每轮从 100% 到 130%，再降到 50% 并回到 100%。
void Tick(SDL_Window* window) {
  const double now = Now();
#ifndef _WIN32
  if (release_at && now >= release_at) {
    SendButton(false);
    release_at = 0;
  }
#endif
  if (pending) {
    if (now - start > 1000) Fail("missed click or stalled frame");
    return;
  }
  if (!next_click) next_click = now + 500;
  if (now < next_click) return;
  const int n = step_index % steps;
  const int direction = n < 6 || n >= 22 ? 1 : -1;
  SDL_Event click{};
  click.button.windowID = SDL_GetWindowID(window);
  click.button.button = SDL_BUTTON_LEFT;
  click.button.x = level*44 - (direction > 0 ? 36 : 132);
  click.button.y = level*29 - 18;
  level += direction;
  start = now;
  pending = true;
  resized = submitted = false;
#ifndef _WIN32
  if (step_index < steps) {
    Press(window, click.button.x, click.button.y, n == 0 || n == 6 || n == 22);
    return;
  }
#endif
  for (auto type : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP}) {
    click.type = type;
    click.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
    if (SDL_PushEvent(&click) != 1) Fail("cannot inject zoom click");
  }
}

void Resized(SDL_Window* window) {
  if (!pending || resized) Fail("unexpected resize");
  resized = true;
  if (step_index >= steps) transition = Capture(window);
}

void Drawn(SDL_Window* window) {
  compositor = true;
  // 首轮单独记录合成器回执，不把截图开销计入响应时间。
  if (step_index > 0 && step_index <= steps && !pending)
    display_times.push_back(Now() - start);
  if (step_index >= steps && pending && submitted && drawn.pixels.empty()) {
    drawn = Capture(window, true);
    next_click = std::max(next_click, Now() + 17);
    ++confirmations;
  }
}

bool Presented(SDL_Window* window) {
  const double now = Now();
  if (step_index < steps && previous && (step_index || pending)) {
    const double gap = now - previous;
    longest_gap = std::max(longest_gap, gap);
    if (gap > stall_limit) std::fprintf(stderr, "stalled frame at %d%%: %.2f ms\n", level*5, gap);
  }
  previous = now;
  if (!pending || !resized) return false;
  int w, h;
  SDL_GetWindowSize(window, &w, &h);
  if (w != level*44 || h != level*29) Fail("incorrect SDL size");
  if (step_index < steps) {
    const double latency = now - start;
    times.push_back(latency);
    if (latency > p95_limit)
      std::fprintf(stderr, "slow click at %d%% step %d: %.2f ms\n",level*5,step_index+1,latency);
    next_click = start + 55;
  } else if (!submitted) {
    first = Capture(window);
    drawn = {};
    middle = {};
    submitted = true;
    next_click = Now() + 40;
    return false;
  } else {
    if (now < next_click || (compositor && drawn.pixels.empty() && now - start < 250)) {
      if (middle.pixels.empty()) {
        auto sample = Capture(window);
        if (Broken(sample, first)) middle = std::move(sample);
      }
      return false;
    }
    Frame stable = Capture(window);
    if (record) {
      char name[80];
      std::snprintf(name,sizeof(name),"frames/%02d-%03d.bmp",step_index-steps+1,level*5);
      (drawn.pixels.empty() ? transition : drawn).Save(name);
    }
    const bool bad_resize = Broken(transition, stable);
    const bool bad_first = Broken(first, stable);
    const bool bad_stable = Broken(stable, stable);
    const bool bad_middle = !middle.pixels.empty() && Broken(middle, stable);
    const bool bad_drawn = compositor && (drawn.pixels.empty() || Broken(drawn, Capture(window, true)));
    if (bad_middle || bad_drawn || bad_resize || bad_first || bad_stable) {
      std::fprintf(stderr, "flash at %d%% step %d (resize=%d first=%d stable=%d middle=%d compositor=%d)\n",
                   level*5, step_index-steps+1, bad_resize, bad_first, bad_stable, bad_middle, bad_drawn);
      if (!flashes++) {
        transition.Save("resize.bmp");
        first.Save("first.bmp");
        stable.Save("stable.bmp");
        if (bad_middle) middle.Save("middle.bmp");
        if (!drawn.pixels.empty()) drawn.Save("compositor.bmp");
      }
    }
  }
  pending = false;
  return ++step_index == 2*steps;
}

int Result() {
  if (step_index != 2*steps) return 1;
  std::sort(times.begin(), times.end());
  const double p95 = times[static_cast<size_t>(std::ceil(steps * 0.95)) - 1];
  std::printf("zoom: %d clicks, median %.2f ms, p95 %.2f ms, max %.2f ms, longest frame %.2f ms, flashes %d/%d\n",
              steps,(times[steps/2-1]+times[steps/2])/2,p95,times.back(),longest_gap,flashes,steps);
  if (compositor) {
    std::printf("compositor confirmations: %d/%d\n", confirmations, steps);
    if (!display_times.empty()) {
      std::sort(display_times.begin(), display_times.end());
      const auto index = static_cast<size_t>(std::ceil(display_times.size() * 0.95)) - 1;
      std::printf("compositor timing: %zu/%d, p95 %.2f ms, max %.2f ms\n",
                  display_times.size(), steps, display_times[index], display_times.back());
    }
  }
  const bool slow = p95 > p95_limit || times.back() > stall_limit || longest_gap > stall_limit;
  std::printf("timing=%s (p95 <= %.2f ms, peak <= %.0f ms), frames=%s\n",
              slow ? "FAIL" : "PASS", p95_limit, stall_limit, flashes ? "FAIL" : "PASS");
  return flashes || slow;
}
}  // namespace zoom_test
