# Developer guide

[Back to README](../README.en.md) · [简体中文](development.md)

## Build from source

### Linux

Run these commands from the repository root.

```bash
sudo apt install cmake g++ make pkg-config libsdl2-dev libimgui-dev libgl-dev libx11-dev libxext-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/virtual-gamepad
```

To build a DEB for the build machine's architecture, generate the package in the build directory and copy the finished file to `dist/`.

```bash
cpack --config build/CPackConfig.cmake -B build/packages
mkdir -p dist
cp build/packages/*.deb dist/
```

Run the headless tests with the following command. The UDP loopback tests require permission to create local sockets.

```bash
ctest --test-dir build --output-on-failure
```

Run `virtual-gamepad --help` to list the available options. After installation, type `virtual-gamepad --` and press **Tab** for completions. You may need to reopen the terminal first.

### Cross-compile for Windows x64 on Linux

On Debian or Ubuntu, run these commands from the repository root.

```bash
sudo apt install cmake make g++-mingw-w64-x86-64 curl
./build_windows.sh
```

The script checks SHA-256 hashes and caches SDL2, Dear ImGui, VIIPER 0.10.3 and usbip-win2 0.9.8.1 in `build-win64-posix/deps`. The ZIP includes the standalone VIIPER server and its source archive. Both the API and USB/IP listen on loopback only. The build uses four parallel jobs by default. Use `JOBS=2 ./build_windows.sh` to change the job count. The output is `dist/virtual-gamepad-0.5.0-windows-x64.zip`.

## Zoom regression

With both builds prepared, run the following command on an X11 or XWayland desktop with Wine installed. Use `WINE` to specify a custom Wine executable.

```bash
./tests/zoom.sh
```

The script rebuilds the same test for Linux and Windows. It accepts the two build directories as optional arguments, defaulting to `build` and `build-win64-posix`. Either failure returns a nonzero exit code. For Linux alone, run `cmake --build build --target test_zoom && ./build/test_zoom`. Without a display, use `xvfb-run -a -s '-screen 0 1920x1080x24' ./tests/zoom.sh`. Build the Windows test with `cmake --build build-win64-posix --target test_zoom`, then run `test_zoom.exe` alongside the matching `SDL2.dll`.

The test uses a separate profile and no virtual device. Both passes click through 100% → 130% → 50% → 100%. The first measures 32 clicks without taking screenshots. On Linux it sends separate X11 presses and releases at a fixed screen position until the direction changes, so missed clicks after shrinking fail the test. It fails if the 95th percentile exceeds 33.33 ms or a click or frame gap exceeds 100 ms. The second checks each client frame from resize until at least 40 ms after the first presentation. On X11 compositors that acknowledge frames, the test also reports acknowledgement latency and compares the title bar and client area at acknowledgement against a later frame. Wrong sizes, blank frames, more than 0.1% pure black pixels or more than 0.5% changed pixels fail the test.

The script writes reports and the first failed image set under `out/zoom-linux/` and `out/zoom-windows/`. Set `VGP_ZOOM_FRAMES=1` to save all transition frames. This test runs locally only. Wine timings depend on the graphics driver.

## Source layout

| Path | Purpose |
|---|---|
| `src/main.cpp` | Window and renderer initialization, event loop |
| `src/app/` | Command-line arguments and version information |
| `src/gamepad/` | Controller state, Linux and Windows backends, Windows driver and Xbox 360 reports |
| `src/network/` | TOML profile storage and validation, input mapping, packet encoding and timed UDP transmission |
| `src/ui/` | Gamepad panel and F8 settings |
| `src/zoom/` | Zoom anchors, X11 and Windows resizing, diagnostic logs |

## Publish a GitHub release (maintainers)

Release notes come from the matching `### version` section in `VERSION.md`. Use level-four headings to group changes. Missing, empty or duplicate sections stop publication. Rerunning the tag workflow updates both the notes and the assets.

Pushing a tag that matches the project version triggers a build of the Linux amd64 `.deb` and Windows x64 `.zip`. The workflow generates SHA-256 checksums for both packages and publishes the files to GitHub Releases. For the current source version, run the following commands.

```bash
git tag v0.5.0
git push origin v0.5.0
```

The tag version must match the project version in `CMakeLists.txt` or the workflow stops. Running **Build and release Linux and Windows packages** manually from GitHub Actions produces an artifact without creating a release.
