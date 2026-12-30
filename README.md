# virtual_gamepad_linux

**简体中文** · [English](README.en.md)

一款适用于 Linux 和 Windows x64 的虚拟手柄控制面板，可用鼠标模拟 Xbox 360 手柄输入。现支持通过 UDP 将输入发送给仿真程序。两种输出可同时使用。

<img src="docs/images/virtual-gamepad.png" width="440" alt="虚拟手柄 50% 缩放预览，双摇杆已锁定，UDP 待机">

## 安装与启动

从 [最新版本的 Assets](https://github.com/niujiao1121/virtual_gamepad_linux/releases/latest) 下载对应平台的安装包。使用 F8 设置和 UDP 发送需要 **0.5.0 或更高版本**。

### Linux（Debian / Ubuntu，amd64）

下载 `.deb` 文件，在下载目录打开终端，安装并启动手柄。

```bash
sudo apt install ./virtual-gamepad-linux_*_amd64.deb
virtual-gamepad
```

如果目录里有多个版本，请把 `*` 换成具体版本号。若无法打开 `/dev/uinput`，请注销并重新登录桌面，再以普通用户启动程序。

### Windows x64

1. 完整解压 `virtual-gamepad-<版本>-windows-x64.zip`，保留 `viiper.exe`、`SDL2.dll` 和 `driver` 文件夹。
2. 双击 `virtual-gamepad.exe`，程序会自动启动 [VIIPER](https://github.com/Alia5/VIIPER)。需要 Windows 10 1903 或更高版本。界面优先使用 Direct3D 11，初始化失败时自动切换到软件绘制。
3. 首次启用虚拟手柄时，若缺少 [usbip-win2](https://github.com/vadimgrn/usbip-win2) 驱动，选择“是”并批准 Windows 管理员授权。程序会显示安装进度并自动连接。若选择跳过，稍后可点击 **Reconnect** 重试。仅在提示时手动重启 Windows。
4. 面板显示 `READY` 后，按 **Win + R**，输入 `joy.cpl` 测试手柄。

## 常用操作

| 目的 | 操作 |
|---|---|
| 按键、十字键和 LS / RS | 按住左键，松开即释放。开启 **Hold Mode** 后，单击保持，再点释放 |
| 摇杆 | 拖动后松开自动回中。在目标位置**双击左键锁定**（圆环变绿，中心显示 `L`），再次双击解锁回中 |
| 扳机 LT / RT | 拖动滑条调节，松开保持，拖到最左端归零 |
| 复位 | 点击 **Reset** 清除所有输入并关闭 **Hold Mode** |
| 缩放 | 点击右下角的 **−** 或 **+**，自动记住大小 |
| 设置 | 点击窗口标题栏，再按 **F8** |

窗口默认置顶。Windows 下先激活接收程序，再点击手柄控件，接收程序会保持在前台。

## 通过 UDP 发送输入

只用 UDP 时，可在 Linux 运行 `virtual-gamepad --network-only`，在 Windows PowerShell 运行 `.\virtual-gamepad.exe --network-only`。这样会跳过虚拟手柄创建和驱动安装提示。

1. 按 **F8** 打开设置，在 **General** 中勾选 **Network output**。如需同时使用本地手柄，同时勾选 **Virtual gamepad**。
2. 填写接收端的 IPv4 地址、端口和发送频率。新建方案默认以 50 Hz 向 `127.0.0.1:9000` 发送左摇杆的 X、Y 值，两个数以空格分隔。
3. 点击 **Apply & Start** 保存并开始发送。**Apply** 和 **OK** 只保存并进入待机。
4. 再按 **F8** 查看最近一帧报文，点击 **Stop** 停止发送。重启程序后需手动开始发送。

启用 **Network output** 并应用后，中央屏幕会显示待机（`STANDBY`）、发送中（`SENDING`）或错误（`ERROR`）。点击 **Stop** 返回待机，关闭网络输出并应用后才会隐藏屏幕。

> 打开设置会释放锁定的输入，UDP 仍会继续发送。**TX** 只表示本机发送成功。**Stop** 不会发送停止指令，接收端需自行处理通信超时。

在 **Profiles** 中加载或保存 TOML 方案，在 **Mapping** 中设置映射并预览报文。加载后需点击 **Apply**、**OK** 或 **Apply & Start** 才会生效。

[配置文件手册](docs/profiles.md) · [构建与发布](docs/development.md) · [版本记录](VERSION.md)
