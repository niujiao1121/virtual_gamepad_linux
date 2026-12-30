#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
build="$PWD/build-win64"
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
  fetch ViGEmBus.exe https://github.com/nefarius/ViGEmBus/releases/download/v1.22.0/ViGEmBus_1.22.0_x64_x86_arm64.exe 89220a7865076b342892f98865f3499fb7c4cfd673159e89d352c360fd014c6a
  fetch vgp-sdl.tgz https://www.libsdl.org/release/SDL2-devel-2.30.2-mingw.tar.gz f2a1759450cd85416beec9ba355c243ae5f145dd9f9c502ec3d14186dd5d941a
  fetch vgp-imgui.tgz https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.90.9 04943919721e874ac75a2f45e6eb6c0224395034667bf508923388afda5a50bf
  fetch vgp-sdk.tgz https://codeload.github.com/nefarius/ViGEmClient/tar.gz/refs/tags/v1.16.18.0 5f0359ed14d20fb53869c5b1614b6296948295f3220e7d350b08f82492464c10
  fetch vgp-client.zip https://api.nuget.org/v3-flatcontainer/nefarius.vigem.client/1.21.256/nefarius.vigem.client.1.21.256.nupkg ff460031b33e0882cd1166fe2d072d0fe97578480c61ed85dccfa6c930fdb55e
  for archive in vgp-{sdl,imgui,sdk}.tgz; do tar xf "$archive"; done
  # 官方 NuGet 的 Costura 资源包含独立的 x64 原生 DLL，无需 .NET。
  python3 - <<'PY'
import hashlib, pathlib, zipfile
with zipfile.ZipFile("vgp-client.zip") as package:
    data = package.read("lib/netstandard2.0/Nefarius.ViGEm.Client.dll")
for offset in range(4, len(data)-64):
    if data[offset:offset+2] != b"MZ":
        continue
    size = int.from_bytes(data[offset-4:offset], "little")
    dll = data[offset:offset+size]
    if hashlib.sha256(dll).hexdigest() == "00303f99e1968d523fbd08a7c691d60d145b7335059ec593947841d124c10875":
        pathlib.Path("ViGEmClient.dll").write_bytes(dll)
        break
else:
    raise SystemExit("ViGEmClient x64 DLL checksum mismatch")
PY
)
cmake -S . -B "$build" -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel "${JOBS:-4}"
cmake --install "$build" --prefix "$build/package"
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
(cd "$build/package" && zip -FS "$OLDPWD/dist/virtual-gamepad-$version-windows-x64.zip" virtual-gamepad.exe SDL2.dll ViGEmClient.dll README.txt LICENSE-*.txt driver/ViGEmBus.exe)
