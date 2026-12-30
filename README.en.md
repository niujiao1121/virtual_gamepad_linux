# virtual_gamepad_linux

[简体中文](README.md) · **English**

A virtual gamepad control panel for Linux and Windows x64 that lets you simulate Xbox 360 controller input with your mouse. The panel now supports sending inputs to a simulator over UDP. Both outputs can run together.

<img src="docs/images/virtual-gamepad.png" width="440" alt="Virtual gamepad at 50% zoom with both sticks locked and UDP in standby">

## Install and launch

Download the package for your platform under **Assets** on the [latest release page](https://github.com/niujiao1121/virtual_gamepad_linux/releases/latest). F8 settings and UDP output require **0.5.0 or later**.

### Linux (Debian / Ubuntu, amd64)

Download the `.deb` file, open a terminal in the download directory and run these commands.

```bash
sudo apt install ./virtual-gamepad-linux_*_amd64.deb
virtual-gamepad
```

If the directory contains multiple versions, replace `*` with the version you want. If the app cannot open `/dev/uinput`, sign out of your desktop session, sign back in and launch the app as a regular user.

### Windows x64

1. Extract the entire `virtual-gamepad-<version>-windows-x64.zip` archive. Keep `viiper.exe`, `SDL2.dll` and the `driver` folder.
2. Double-click `virtual-gamepad.exe`. The panel starts [VIIPER](https://github.com/Alia5/VIIPER) automatically. Requires Windows 10 version 1903 or later. The panel uses Direct3D 11 and falls back to software rendering if initialization fails.
3. If the [usbip-win2](https://github.com/vadimgrn/usbip-win2) driver is missing when you enable the virtual controller, select **Yes** and approve the Windows administrator prompt. The app shows installation progress and connects automatically. If you skip installation, click **Reconnect** to retry. Restart Windows manually if prompted.
4. When the panel shows `READY`, press **Win + R** and run `joy.cpl` to test the controller.

## Controls

| Task | Action |
|---|---|
| Buttons, D-pad and LS / RS | Hold the left mouse button to press. With **Hold Mode** on, click once to hold and again to release. |
| Sticks | Drag and release to center. **Double-click the desired position to lock** (green rings with an `L` in the center). Double-click again to unlock and center. |
| Triggers (LT / RT) | Drag to set the value. It stays when released. Drag fully left to reset. |
| Reset | Click **Reset** to clear all inputs and turn off **Hold Mode**. |
| Zoom | Click **−** or **+** in the lower right. The app remembers the size. |
| Settings | Click the window title bar, then press **F8**. |

The gamepad stays on top by default. On Windows, activate the receiving app first. It stays in the foreground when you click the gamepad controls.

## Send inputs over UDP

For UDP alone, run `virtual-gamepad --network-only` on Linux or `.\virtual-gamepad.exe --network-only` in Windows PowerShell. This skips virtual controller creation and driver installation prompts.

1. Press **F8** and enable **Network output** under **General**. Enable **Virtual gamepad** as well to use both outputs.
2. Enter the receiver’s IPv4 address, port and send rate. A new profile defaults to `127.0.0.1:9000` at 50 Hz and sends the left stick’s X and Y values separated by a space.
3. Click **Apply & Start** to save and start sending. **Apply** and **OK** save the settings and put the sender in standby.
4. Press **F8** again to inspect the last packet. Click **Stop** to stop sending. Start transmission manually after restarting the app.

With **Network output** enabled and applied, the center display shows `STANDBY`, `SENDING` or `ERROR`. **Stop** returns to standby. To hide the display, disable network output and apply the change.

> Opening settings releases held inputs while UDP transmission continues. **TX** counts successful local sends only. **Stop** sends no stop command. The receiver must handle communication timeouts.

Use **Profiles** to load or save TOML profiles and **Mapping** to configure inputs and preview packets. Apply a loaded profile with **Apply**, **OK** or **Apply & Start**.

[Profile reference](docs/profiles.en.md) · [Build and release](docs/development.en.md) · [Changelog (Chinese)](VERSION.md)
