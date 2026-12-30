Virtual Gamepad | Windows x64

1. 完整解压 ZIP，保留两个 DLL 和 driver 文件夹。双击 virtual-gamepad.exe。
2. 找不到驱动时，选择“是”并确认 Windows 管理员授权。程序会校验并运行
   driver\ViGEmBus.exe，安装完成后自动连接，无需单独下载或手动运行安装器。
   如提示重启，请自行重启 Windows 后重新打开程序。已有可用驱动时跳过安装。
3. 看到 READY 后按 Win+R 输入 joy.cpl，打开 Xbox 360 手柄属性验证输入。
   Reset 释放锁定输入。若取消安装，可重新打开程序再次安装。
4. 先激活接收程序，再点击置顶面板的按键或拖动摇杆。操作区不会激活面板。
   标题栏可正常移动和关闭窗口。观察点击前后标题，若保持 [Background]，
   表示手柄窗口没有成为前台窗口。[Active] 表示手柄当前占用前台。
   关闭 Hold Mode 并解除锁定后，
   把摇杆拖出窗口再松开，检查接收端的轴是否回中。
5. 窗口需要 OpenGL 3.0。双击启动不打开控制台，启动错误会弹窗提示。
   右下角 - / + 可原位连续点击，缩放范围为 50% 到 130%。
   使用 --no-always-on-top 取消置顶。缩放保存在 %APPDATA%\virtual-gamepad。

ViGEmBus 1.22.0 已停止维护。该驱动安装在系统中，删除程序目录不会卸载驱动。
其他软件可能也在使用该驱动。如确认不再需要，可从 Windows 已安装的应用中卸载。
官方来源 https://github.com/nefarius/ViGEmBus/releases/tag/v1.22.0
