#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
build="$PWD/build-win64-posix"
mkdir -p "$build/deps" dist
(
  cd "$build/deps"
  # 固定下载版本并在解压前检查内容，已有缓存时可离线重建。
  fetch() {
    local name=$1 url=$2 hash=$3
    if [[ ! -f "$name" ]]; then
      curl -fSL --retry 3 "$url" -o "$name.part"
      mv "$name.part" "$name"
    fi
    echo "$hash  $name" | sha256sum -c -
  }
  fetch viiper-0.10.3.exe https://github.com/Alia5/VIIPER/releases/download/v0.10.3/viiper-windows-amd64.exe f5ef497871cfd6ceee7819964a6759a73eb7c7de2b4ce6ac471974d5b2b96f81
  fetch VIIPER-0.10.3.tar.gz https://codeload.github.com/Alia5/VIIPER/tar.gz/refs/tags/v0.10.3 e727e6847d25c66a00a0dbae150ce0abe62fbab250683c93d1e883d9fdb5ffc3
  fetch USBip-0.9.8.1-x64.exe https://github.com/vadimgrn/usbip-win2/releases/download/v.0.9.8.1/USBip-0.9.8.1-x64.exe 38cad6d4432b52d5bb9409d9ad03b72fdffc4ada4cd3a48fbeca1a2752a8518a
  fetch vgp-sdl.tgz https://www.libsdl.org/release/SDL2-devel-2.30.2-mingw.tar.gz f2a1759450cd85416beec9ba355c243ae5f145dd9f9c502ec3d14186dd5d941a
  fetch vgp-imgui.tgz https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.90.9 04943919721e874ac75a2f45e6eb6c0224395034667bf508923388afda5a50bf
  for archive in vgp-{sdl,imgui}.tgz; do tar xf "$archive"; done
  tar xf VIIPER-0.10.3.tar.gz VIIPER-0.10.3/LICENSE.txt
)
cmake -S . -B "$build" -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++-posix -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel "${JOBS:-4}"
cmake --install "$build" --prefix "$build/package"
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
# 从明确的文件列表新建压缩包，避免增量打包混入旧版文件。
(cd "$build/package" && cmake -E tar cf "$build/windows-x64.zip" --format=zip -- \
  virtual-gamepad.exe SDL2.dll viiper.exe VIIPER-0.10.3.tar.gz driver/USBip-0.9.8.1-x64.exe THIRD_PARTY_NOTICES.txt)
mv "$build/windows-x64.zip" "dist/virtual-gamepad-$version-windows-x64.zip"
