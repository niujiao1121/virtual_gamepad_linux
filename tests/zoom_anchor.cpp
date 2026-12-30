#include "zoom/zoom_anchor.h"
#include <stdexcept>

using Point = ZoomAnchor::Point;
void Check(Point actual, Point expected) {
  if (actual.x != expected.x || actual.y != expected.y)
    throw std::runtime_error("zoom geometry drift");
}

int main() {
  for (Point start : {Point{400, 200}, Point{7, 3}, Point{-7, 0}, Point{-1910, -90}}) {
    const Point bounds = start.x < -100 ? Point{-1920, -100} : Point{0, 0};
    ZoomAnchor anchor;
    Point pos = start;
    int step = 20;
    for (int cycle = 0; cycle < 100; ++cycle) {
      for (int target : {26, 10, 20}) {
        while (step != target) {
          const int next = step + (step < target ? 1 : -1);
          // 模拟分数 DPI 引入的边框与实际落点取整误差。
          const int delta = step % 2;
          pos = anchor.Resize(pos, 44 * step + delta, 29 * step, 44 * next, 29 * next,
                              bounds);
          Check(pos, {std::max(start.x + 44 * (20 - next), std::min(start.x, bounds.x)),
                      std::max(start.y + 29 * (20 - next), std::min(start.y, bounds.y))});
          pos.x += next % 2;
          anchor.last = pos;
          step = next;
        }
      }
      Check(pos, start);
    }
    Check(anchor.Resize({500, 400}, 880, 580, 924, 609, bounds), {456, 371});
  }
}
