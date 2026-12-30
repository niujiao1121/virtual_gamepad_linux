#pragma once

#include <algorithm>

// 缩放过程中保留原始右下角。工作区边缘的临时避让不能改变下一步的基准。
struct ZoomAnchor {
  struct Point { int x, y; };
  Point origin{}, corner{}, last{};
  bool valid = false;

  Point Resize(Point pos, int w, int h, int width, int height, Point minimum) {
    // 实际位置和上次落点不同，说明窗口已被用户或系统移动。
    if (!valid || pos.x != last.x || pos.y != last.y) {
      origin = pos;
      corner = {pos.x + w, pos.y + h};
      valid = true;
    }
    // Windows 的不可见边框可能已经在工作区外，允许回到该初始位置。
    last = {std::max(corner.x - width, std::min(origin.x, minimum.x)),
            std::max(corner.y - height, std::min(origin.y, minimum.y))};
    return last;
  }
};
