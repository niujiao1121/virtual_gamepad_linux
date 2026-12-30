#include <windows.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <setupapi.h>

#include <filesystem>
#include <memory>
#include <vector>
#include "gamepad/virtual_gamepad.h"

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

// 安装器会卸载已有版本。设备接口尚未就绪时，不应误触发重装。
bool UsbipRegistered() {
  constexpr auto key = LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{199505b0-b93d-4521-a8c7-897818e0205a}_is1)";
  auto registered = [=](HKEY root, REGSAM view) {
    HKEY handle{};
    auto result = RegOpenKeyExW(root, key, 0, KEY_QUERY_VALUE | view, &handle);
    if (result == ERROR_SUCCESS) RegCloseKey(handle);
    return result != ERROR_FILE_NOT_FOUND && result != ERROR_PATH_NOT_FOUND;
  };
  return registered(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY) ||
         registered(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY) ||
         registered(HKEY_CURRENT_USER, 0);
}

DWORD RunInstaller() {
  // 从程序目录定位安装器，不通过 PATH 搜索。校验到运行期间禁止改写。
  wchar_t exe[32768];
  DWORD n = GetModuleFileNameW(nullptr, exe, 32768);
  if (!n || n == 32768) return ERROR_BAD_PATHNAME;
  auto dir = std::filesystem::path(exe).parent_path() / L"driver";
  auto path = dir / L"USBip-0.9.8.1-x64.exe";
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
  // 仅安装驱动和客户端及其运行库，保留进度窗口和系统授权，不关闭其他程序。
  info.lpParameters = L"/SP- /SILENT /SUPPRESSMSGBOXES /TYPE=compact /TASKS=vcredist "
                      L"/NOCLOSEAPPLICATIONS /NORESTART /RESTARTEXITCODE=3010";
  info.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&info)) return GetLastError();
  Handle process(info.hProcess, CloseHandle);
  if (!process) return ERROR_INVALID_HANDLE;
  if (WaitForSingleObject(process.get(), INFINITE) != WAIT_OBJECT_0) return GetLastError();
  DWORD code = 0;
  if (!GetExitCodeProcess(process.get(), &code)) return GetLastError();
  // 仅转换安装器进程自身的取消码，避免与 Win32 文件或权限错误混淆。
  if (code == 2 || code == 5) return ERROR_INSTALL_USEREXIT;
  return code;
}
}  // namespace

// 与 VIIPER 的 Windows 自动挂载逻辑使用同一 USB/IP 设备接口。
DWORD UsbipDriverStatus() {
  constexpr GUID guid{0xb4030c06, 0xdc5f, 0x4fcc,
                      {0x87, 0xeb, 0xe5, 0x51, 0x5a, 0x09, 0x35, 0xc0}};
  auto devices = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                     DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (devices == INVALID_HANDLE_VALUE) return GetLastError();
  SP_DEVICE_INTERFACE_DATA data{};
  data.cbSize = sizeof(data);
  DWORD result = SetupDiEnumDeviceInterfaces(devices, nullptr, &guid, 0, &data)
                     ? ERROR_SUCCESS : GetLastError();
  SetupDiDestroyDeviceInfoList(devices);
  return result == ERROR_NO_MORE_ITEMS ? ERROR_DEVICE_NOT_CONNECTED : result;
}

void VirtualGamepadDevice::CreateWithSetup() {
  // 仅在找不到总线时询问。权限或设备槽位问题不应触发重装。
  if (Create() || code_ != ERROR_DEVICE_NOT_CONNECTED) return;
  constexpr auto title = L"Virtual Gamepad";
  if (UsbipRegistered()) {
    Fail(ERROR_NOT_READY, "USBip driver unavailable. Restart Windows or check the existing installation.");
    return;
  }
  if (MessageBoxW(nullptr,
      L"VIIPER 需要 USB/IP 驱动。是否一键安装随包提供的 usbip-win2 0.9.8.1？\n\n"
      L"请在 Windows 授权窗口中确认。安装完成后程序将自动连接手柄，不会自动重启电脑。"
      L"选择“否”可跳过，之后点击 Reconnect 可重试。", title, MB_YESNO | MB_ICONQUESTION) != IDYES) return;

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
    if (Create() || code_ != ERROR_DEVICE_NOT_CONNECTED) return;
    Sleep(500);
  }
  MessageBoxW(nullptr, L"安装已完成，驱动暂未就绪。请点击 Reconnect 或重启 Windows。",
              title, MB_ICONINFORMATION);
}
