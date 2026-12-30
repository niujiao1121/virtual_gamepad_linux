#include <windows.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <ViGEmClient.h>

#include <filesystem>
#include <memory>
#include <vector>
#include "virtual_gamepad.h"

namespace {
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;

bool VerifyInstaller(HANDLE file) {
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
      size.QuadPart > 32 * 1024 * 1024) return false;
  std::vector<BYTE> bytes(static_cast<size_t>(size.QuadPart));
  DWORD count = 0;
  if (!ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr)
      || count != bytes.size()) return false;
  BYTE digest[32];
  DWORD length = sizeof(digest);
  if (!CryptHashCertificate2(L"SHA256", 0, nullptr, bytes.data(), count, digest, &length)
      || length != sizeof(digest)) return false;
  constexpr char hex[] = "0123456789abcdef";
  std::string hash;
  for (BYTE b : digest) {
    hash += hex[b >> 4];
    hash += hex[b & 15];
  }
  return hash == DRIVER_SHA256;
}

DWORD RunInstaller() {
  // 从程序目录定位安装器，不通过 PATH 搜索。校验到运行期间禁止改写。
  wchar_t exe[32768];
  DWORD n = GetModuleFileNameW(nullptr, exe, 32768);
  if (!n || n == 32768) return ERROR_BAD_PATHNAME;
  auto dir = std::filesystem::path(exe).parent_path() / L"driver";
  auto path = dir / L"ViGEmBus.exe";
  HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (raw == INVALID_HANDLE_VALUE) return GetLastError();
  Handle file(raw, CloseHandle);
  if (!VerifyInstaller(file.get())) return ERROR_INVALID_DATA;

  SHELLEXECUTEINFOW info{};
  info.cbSize = sizeof(info);
  info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
  info.lpVerb = L"runas";
  info.lpFile = path.c_str();
  info.lpDirectory = dir.c_str();
  info.lpParameters = L"/exenoui /passive /norestart";
  info.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&info)) return GetLastError();
  Handle process(info.hProcess, CloseHandle);
  if (!process) return ERROR_INVALID_HANDLE;
  if (WaitForSingleObject(process.get(), INFINITE) != WAIT_OBJECT_0) return GetLastError();
  DWORD code = 0;
  if (!GetExitCodeProcess(process.get(), &code)) return GetLastError();
  return code;
}
}  // namespace

void VirtualGamepadDevice::CreateWithSetup() {
  // 仅在启动时找不到总线才询问。权限或设备槽位问题不应触发重装。
  if (Create() || code_ != VIGEM_ERROR_BUS_NOT_FOUND) return;
  constexpr auto title = L"Virtual Gamepad";
  if (MessageBoxW(nullptr,
      L"未检测到虚拟手柄驱动。是否安装随包提供的 ViGEmBus 1.22.0？\n\n"
      L"该驱动已停止维护。安装需要管理员确认，完成后会自动连接手柄。"
      L"选择“否”可跳过安装。", title, MB_YESNO | MB_ICONQUESTION) != IDYES) return;

  DWORD result = RunInstaller();
  if (result == ERROR_CANCELLED || result == ERROR_INSTALL_USEREXIT) return;
  if (result == ERROR_SUCCESS_REBOOT_REQUIRED || result == ERROR_SUCCESS_REBOOT_INITIATED) {
    MessageBoxW(nullptr, L"驱动安装需要重启。请保存工作后重启 Windows，再打开程序。",
                title, MB_ICONINFORMATION);
    return;
  }
  if (result != ERROR_SUCCESS) {
    auto message = L"无法安装驱动，错误码 " + std::to_wstring(result) +
                   L"。请完整解压官方安装器所在的 driver 文件夹后重试。";
    MessageBoxW(nullptr, message.c_str(), title, MB_ICONERROR);
    return;
  }
  // 等待 Windows 即插即用服务公布新的设备接口。
  for (int i = 0; i < 10; ++i) {
    if (Create() || code_ != VIGEM_ERROR_BUS_NOT_FOUND) return;
    Sleep(500);
  }
  MessageBoxW(nullptr, L"安装已完成，驱动暂未就绪。请点击 Reconnect 或重启 Windows。",
              title, MB_ICONINFORMATION);
}
