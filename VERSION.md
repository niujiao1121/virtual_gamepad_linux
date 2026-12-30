# 版本说明

当前版本：`0.4.2`

## 变更

### 0.4.2

- Windows 首次显示前设置 WS_EX_NOACTIVATE，窗口移动、缩放和鼠标点击时禁止自动激活
- Windows 标题栏显示版本和手柄窗口的实际前台状态，便于排查失焦问题
- GitHub Release 同时提供 Linux amd64 和 Windows x64 安装包及 SHA-256 校验文件
- Windows 面板客户区响应鼠标时保留接收端焦点，补处理后台拖出窗口后的松键
- Windows 使用 GUI 子系统，双击启动不再打开控制台，启动失败时弹窗提示
- 缩放时固定窗口右下角和按钮大小，允许在原位连续点击，放大时保留可见标题栏
- 恢复右摇杆下方的标签、坐标与 RS，Windows 合并窗口移动和缩放，连续点击结束后保存设置
- 增加 MinGW-w64 交叉编译和 Windows x64 ZIP 打包脚本
- 通过 ViGEmBus 创建虚拟 Xbox 360 手柄，支持重连和错误诊断
- 随包提供 ViGEmBus 1.22.0 离线安装器，启动时检测缺失、询问安装并自动重连
- 增加 Windows 缩放配置保存和跨平台输入映射测试

### 0.4.0

- 提供标准 Debian 软件包，可用 `apt install ./包名.deb` 安装
- 安装后可在任意目录通过 `virtual-gamepad` 启动
- 增加 Bash、Zsh 和 Fish 命令行参数补全
- 增加 `--help`、`--version` 和窗口置顶开关
- 软件包自动安装 `uinput` 加载配置与 `udev` 用户访问规则
- 增加 GitHub Actions：版本标签自动构建 `.deb` 并创建 GitHub Release
- 统一使用标准 CMake 构建入口，移除 `build.sh` 和 `run.sh`
- 增加版本、帮助和非法参数的 CTest 冒烟测试
- 将单体 `main.cpp` 按应用生命周期、CLI、控制面板和设备层拆分

### 0.3.0

- 改为圆角矩形仪表盘窗口，移除不规则手柄轮廓 mask
- 状态屏暴露完整原始错误和设备诊断行，包括 path、fd、errno、VID:PID
- 错误源字符串英文化，与默认 ImGui 字体兼容
- 配色统一为 teal accent，并扁平化按钮、摇杆、扳机和工具栏控件
- 恢复为普通系统窗口，使用系统窗口栏移动/关闭，并通过底部按钮固定比例缩放

### 0.2.1

- 新建 Linux 虚拟手柄项目
- 提供 SDL2 + Dear ImGui 控制面板
- 通过 `uinput` 暴露标准 Xbox 风格输入设备
- 增加真实手柄风格布局
- 增加摇杆锁定、独立 `LS/RS`、全局 `Hold Mode`
- 支持右键拖动窗口
- 改为不规则手柄窗口轮廓
- 将退出按钮和底部控件收进手柄区域内
