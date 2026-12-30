#include "app/cli.h"

#include "app/app_version.h"

#include <cstdio>
#include <string_view>

namespace {

void PrintHelp(const char* program) {
  std::printf(
#ifdef _WIN32
      "Virtual Gamepad for Windows %s\n"
#else
      "Virtual Gamepad for Linux %s\n"
#endif
      "\n"
      "用法: %s [选项]\n"
      "\n"
      "点击标题栏聚焦后按 F8 打开设置，Esc 关闭设置。\n\n"
      "选项:\n"
      "  -h, --help              显示帮助并退出\n"
      "  -V, --version           显示版本并退出\n"
      "      --network-only      仅启用网络待机，跳过虚拟设备初始化\n"
      "      --always-on-top     窗口保持置顶（默认）\n"
      "      --no-always-on-top  不让窗口保持置顶\n",
      kAppVersion, program);
}

}  // namespace

int ParseArguments(int argc, char** argv, CliOptions* options) {
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "-h" || arg == "--help") {
      PrintHelp(argv[0]);
      return 1;
    }
    if (arg == "-V" || arg == "--version") {
      std::printf("virtual-gamepad %s\n", kAppVersion);
      return 1;
    }
    if (arg == "--network-only") {
      options->network_only = true;
      continue;
    }
    if (arg == "--always-on-top") {
      options->always_on_top = true;
      continue;
    }
    if (arg == "--no-always-on-top") {
      options->always_on_top = false;
      continue;
    }
    std::fprintf(stderr, "未知选项: %s\n请运行 \"%s --help\" 查看用法。\n",
                 argv[i], argv[0]);
    return -1;
  }
  return 0;
}
