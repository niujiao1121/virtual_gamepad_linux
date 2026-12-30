# 开发指南

[返回首页](../README.md) · [English](development.en.md)

## 从源码构建

### Linux

在项目根目录运行以下命令。

```bash
sudo apt install cmake g++ make pkg-config libsdl2-dev libimgui-dev libgl-dev libx11-dev libxext-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/virtual-gamepad
```

如需自行生成 DEB 安装包，在构建目录中运行打包流程，再将成品复制到 `dist/`。架构由构建机器决定。

```bash
cpack --config build/CPackConfig.cmake -B build/packages
mkdir -p dist
cp build/packages/*.deb dist/
```

运行无图形界面的测试（包括本机 UDP 回环，需要允许创建套接字）：

```bash
ctest --test-dir build --output-on-failure
```

命令行选项可通过 `virtual-gamepad --help` 查看。安装后输入
`virtual-gamepad --` 再按 `Tab` 可补全参数；新安装补全后可能需要重新打开终端。

### 从 Linux 交叉编译 Windows x64

在 Debian 或 Ubuntu 的项目根目录运行

```bash
sudo apt install cmake make g++-mingw-w64-x86-64 curl
./build_windows.sh
```

脚本校验 SDL2、Dear ImGui、VIIPER 0.10.3 和 usbip-win2 0.9.8.1 的 SHA-256，缓存到
`build-win64-posix/deps`。Windows 包附带独立的 VIIPER 服务及对应源码，API 和 USB/IP 只监听本机回环地址。
默认并行度为 4，可通过
`JOBS=2 ./build_windows.sh` 调整。产物为 `dist/virtual-gamepad-0.5.0-windows-x64.zip`。

## 缩放回归测试

完成上面的两端构建并安装 Wine 后，在 X11 或 XWayland 桌面运行以下命令。可用环境变量 `WINE` 指定 Wine 可执行文件。

```bash
./tests/zoom.sh
```

脚本会重新编译并运行同一套 Linux 和 Windows 测试。可依次传入两个构建目录，默认使用 `build` 和 `build-win64-posix`。任一端失败，脚本返回非零退出码。仅测 Linux 可运行 `cmake --build build --target test_zoom && ./build/test_zoom`。无桌面时可用 `xvfb-run -a -s '-screen 0 1920x1080x24' ./tests/zoom.sh`。如需单独生成 Windows 测试程序，运行 `cmake --build build-win64-posix --target test_zoom`，再将 `test_zoom.exe` 与对应的 `SDL2.dll` 放在同一目录运行。

测试使用独立配置，不创建虚拟设备。两轮都按 100% → 130% → 50% → 100% 连点缩放。

- 第一轮只计时。Linux 在同方向连点时固定屏幕坐标，分开发送按下和松开事件，检查窗口缩小后是否漏点。32 次点击的 P95 超过 33.33 毫秒，或单次响应、相邻帧间隔超过 100 毫秒，就判定失败。
- 第二轮从窗口改变尺寸到首次提交后至少 40 毫秒，逐帧检查客户区。支持绘制回执的 X11 合成器还会单独报告确认耗时，并在收到回执时检查标题栏与客户区是否同步。尺寸错误、空白帧、纯黑像素超过 0.1%，或与稳定帧相比变化的像素超过 0.5%，均判定失败。

脚本把报告和首组异常截图分别写入 `out/zoom-linux/` 与 `out/zoom-windows/`。设置 `VGP_ZOOM_FRAMES=1` 可保留所有过渡帧。这项测试只在本地运行。Wine 的计时受图形驱动影响。

## 源码结构

| 路径 | 用途 |
|---|---|
| `src/main.cpp` | 初始化窗口和渲染后端，运行事件循环 |
| `src/app/` | 命令行参数与版本信息 |
| `src/gamepad/` | 手柄状态、Linux 和 Windows 虚拟手柄后端、Windows 驱动与 Xbox 360 报告 |
| `src/network/` | TOML 方案读写与校验、输入映射、报文编码与 UDP 定时发送 |
| `src/ui/` | 手柄面板与 F8 设置界面 |
| `src/zoom/` | 缩放锚点、X11 与 Windows 窗口缩放、诊断日志 |

## 发布 GitHub Release（维护者）

发布正文取自 `VERSION.md` 中对应的 `### 版本号` 小节。小节内可以用四级标题分组。缺少记录、内容为空或版本重复时停止发布。重新运行标签发布任务会同步更新正文和附件。

推送与项目版本一致的标签会自动构建 Linux amd64 `.deb` 和 Windows x64 `.zip`，生成两份安装包的 SHA-256 校验文件，
并发布到 GitHub Releases。例如当前版本：

```bash
git tag v0.5.0
git push origin v0.5.0
```

标签版本必须与 `CMakeLists.txt` 中的项目版本一致，否则工作流会停止发布。
也可以在 GitHub Actions 页面手动运行 `Build and release Linux and Windows packages`；
手动运行只生成 Actions artifact，不创建 Release。
