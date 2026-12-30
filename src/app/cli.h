#pragma once

struct CliOptions {
  bool network_only = false;
  bool always_on_top = true;
};

// 0 表示继续启动 GUI，正数表示已经正常输出后退出，负数表示参数错误。
int ParseArguments(int argc, char** argv, CliOptions* options);
