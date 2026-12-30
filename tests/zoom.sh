#!/usr/bin/env bash
# 在 Linux 上用同一套用例测试本机程序和 Windows 交叉编译产物。
set -eu
cd "$(dirname "$0")/.."
linux=${1:-build}
windows=${2:-build-win64-posix}
jobs=${JOBS:-4}
wine=${WINE:-wine}
if ! command -v "$wine" >/dev/null; then
  echo "Windows test requires Wine (set WINE to its executable)." >&2
  exit 1
fi
if [[ ! -f $linux/CMakeCache.txt ]]; then
  cmake -S . -B "$linux" -DCMAKE_BUILD_TYPE=Release
fi
if [[ ! -f $windows/CMakeCache.txt ]]; then
  echo "Run ./build_windows.sh to prepare the Windows build." >&2
  exit 1
fi
cmake --build "$linux" --target test_zoom --parallel "$jobs"
cmake --build "$windows" --target test_zoom --parallel "$jobs"
linux_exe=$(realpath "$linux/test_zoom")
windows_exe=$(realpath "$windows/test_zoom.exe")
result=0
run_zoom_test() {
  local platform=$1
  shift
  local dir="out/zoom-$platform"
  mkdir -p "$dir"
  echo "== $platform =="
  if (cd "$dir" && timeout 60 "$@") >"$dir/result.log" 2>&1; then
    echo PASS
  else
    echo FAIL
    result=1
  fi
  tail -n 40 "$dir/result.log"
}
run_zoom_test linux "$linux_exe"
export WINEDEBUG=${WINEDEBUG:--all}
run_zoom_test windows "$wine" "$windows_exe"
exit "$result"
