#pragma once

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>

// 固定容量的循环日志。每行预留换行和结束符，磁盘和内存都不随点击次数增长。
class ZoomLog {
 public:
  static constexpr std::size_t kLimit = 8192;

  void Record(bool resized, unsigned events, unsigned queue, unsigned resize,
              unsigned draw, unsigned swap, unsigned device, int dpi) {
    auto& line = lines_[next_];
    std::snprintf(line.data(), line.size(),
                  "%s events=%u queue=%u resize=%u draw=%u swap=%u device=%u dpi=%d\n",
                  resized ? "ms:" : "rollback", events, queue, resize, draw, swap, device, dpi);
    next_ = (next_ + 1) % lines_.size();
    if (count_ < lines_.size()) ++count_;
  }

  bool empty() const { return count_ == 0; }

  void Save(const std::filesystem::path& file, const char* renderer) const {
    if (empty()) return;
    // 二进制覆盖写入，避免 Windows 自动扩展换行符。只保留最近一次有缩放的会话。
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return;
    char header[64];
    std::snprintf(header, sizeof(header), "renderer=%.48s\n", renderer ? renderer : "unknown");
    static_assert(sizeof(header) + sizeof(lines_) <= kLimit);
    out << header;
    const auto first = (next_ + lines_.size() - count_) % lines_.size();
    for (std::size_t i = 0; i < count_; ++i)
      out << lines_[(first + i) % lines_.size()].data();
  }

 private:
  std::array<std::array<char, 160>, 50> lines_{};
  std::size_t next_ = 0, count_ = 0;
};
