#include "zoom/zoom_log.h"
#include <climits>
#include <string>

int main() {
  const auto file = std::filesystem::current_path() / "test-zoom-log.tmp";
  ZoomLog log;
  for (unsigned i = 0; i < 100000; ++i)
    log.Record(false, UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX, i, UINT_MAX, INT_MIN);
  log.Save(file, std::string(10000, 'a').c_str());
  if (std::filesystem::file_size(file) > ZoomLog::kLimit) return 1;
  {
    std::ifstream in(file);
    std::string line;
    if (!std::getline(in, line) || line.find("renderer=") != 0) return 2;
    for (unsigned i = 99950; i < 100000; ++i)
      if (!std::getline(in, line) || line.find(" swap=" + std::to_string(i) + " ") == std::string::npos ||
          line.find("dpi=-2147483648") == std::string::npos) return 3;
    if (std::getline(in, line)) return 4;
  }
  // 再次保存短会话应截断旧内容，空会话应保留上次诊断。
  ZoomLog short_log;
  short_log.Record(true, 1, 2, 3, 4, 5, 6, 120);
  short_log.Save(file, "direct3d11");
  ZoomLog{}.Save(file, nullptr);
  const std::string expected = "renderer=direct3d11\nms: events=1 queue=2 resize=3 draw=4 swap=5 device=6 dpi=120\n";
  const bool ok = std::filesystem::file_size(file) == expected.size();
  std::filesystem::remove(file);
  return ok ? 0 : 5;
}
