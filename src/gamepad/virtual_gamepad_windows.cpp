#include <winsock2.h>
#include <windows.h>
#include <filesystem>
#include "gamepad/virtual_gamepad.h"
#include "gamepad/x360_report.h"

DWORD UsbipDriverStatus();

namespace {
struct TcpSocket {
  SOCKET fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  TcpSocket() = default;
  TcpSocket(const TcpSocket&) = delete;
  TcpSocket& operator=(const TcpSocket&) = delete;
  ~TcpSocket() { if (fd != INVALID_SOCKET) closesocket(fd); }

  // 由系统分配两个不同的本机端口，避免干扰用户已安装的 VIIPER。
  unsigned ReservePort() {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int size = sizeof(addr);
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), size) ||
        getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &size)) return 0;
    return ntohs(addr.sin_port);
  }

  bool Connect(unsigned port) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    int ms = 200, on = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char*>(&ms), sizeof(ms)) ||
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&on), sizeof(on)))
      return false;
    // Windows 默认连接重试会阻塞 UI。服务尚未启动时尽快返回并重试。
    u_long mode = 1;
    if (ioctlsocket(fd, FIONBIO, &mode)) return false;
    if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr))) {
      if (WSAGetLastError() != WSAEWOULDBLOCK) return false;
      fd_set writable{}, failed{};
      FD_SET(fd, &writable);
      FD_SET(fd, &failed);
      timeval timeout{0, 250000};
      if (select(0, nullptr, &writable, &failed, &timeout) <= 0 ||
          !FD_ISSET(fd, &writable) || FD_ISSET(fd, &failed)) return false;
    }
    mode = 0;
    return ioctlsocket(fd, FIONBIO, &mode) == 0;
  }

  bool Write(const void* data, int size) {
    auto p = static_cast<const char*>(data);
    while (size > 0) {
      int n = send(fd, p, size, 0);
      if (n <= 0) return false;
      p += n;
      size -= n;
    }
    return true;
  }

  // 消费双向流中的震动反馈，同时检测服务断开。
  bool SendReport(const GamepadState& state) {
    WSAPOLLFD poll{fd, POLLRDNORM, 0};
    int result = WSAPoll(&poll, 1, 0);
    if (result < 0 || (poll.revents & (POLLERR | POLLHUP | POLLNVAL))) return false;
    if (poll.revents & POLLRDNORM) {
      char feedback[512];
      if (recv(fd, feedback, sizeof(feedback), 0) <= 0) return false;
    }
    const auto frame = MakeViiperFrame(state);
    return Write(frame.data(), frame.size());
  }
};

// 每条管理命令使用独立连接，包含结尾的 NUL。服务以换行结束响应。
template <size_t N>
std::string Request(unsigned port, const char (&command)[N], int timeout_ms) {
  TcpSocket socket;
  if (!socket.Connect(port) ||
      setsockopt(socket.fd, SOL_SOCKET, SO_RCVTIMEO,
                 reinterpret_cast<char*>(&timeout_ms), sizeof(timeout_ms)) ||
      !socket.Write(command, N)) return {};
  std::string response;
  char chunk[512];
  while (response.size() < 4096) {
    int n = recv(socket.fd, chunk, sizeof(chunk), 0);
    if (n <= 0) return {};
    response.append(chunk, n);
    if (response.back() == '\n') return response;
  }
  return {};
}
}  // namespace

struct VirtualGamepadDevice::Session {
  HANDLE job = nullptr, process = nullptr;
  unsigned api = 0;
  bool bus = false;
  TcpSocket stream;

  DWORD Start() {
    wchar_t exe[32768];
    DWORD n = GetModuleFileNameW(nullptr, exe, 32768);
    if (!n || n == 32768) return ERROR_BAD_PATHNAME;
    auto path = std::filesystem::path(exe).parent_path() / L"viiper.exe";
    TcpSocket a, b;
    api = a.ReservePort();
    unsigned usb = b.ReservePort();
    if (!api || !usb) return WSAGetLastError();
    auto args = L"\"" + path.wstring() + L"\" server --no-tray --update-notify=none"
                L" --api.auto-attach-local-client=true --api.addr=127.0.0.1:" +
                std::to_wstring(api) + L" --usb.addr=127.0.0.1:" + std::to_wstring(usb);
    // 先挂起子进程，加入作业后才启动。主程序异常退出时一并回收。
    job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                         &limits, sizeof(limits))) return GetLastError();
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(path.c_str(), args.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr,
                        &startup, &info)) return GetLastError();
    process = info.hProcess;
    closesocket(a.fd);
    closesocket(b.fd);
    a.fd = b.fd = INVALID_SOCKET;
    DWORD error = 0;
    if (!AssignProcessToJobObject(job, process) || ResumeThread(info.hThread) == DWORD(-1)) {
      error = GetLastError();
      TerminateProcess(process, 1);
    }
    CloseHandle(info.hThread);
    return error;
  }

  ~Session() {
    if (process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT && bus) {
      stream.SendReport({});
      Request(api, "bus/remove 1", 500);
    }
    if (job) CloseHandle(job);
    if (process) CloseHandle(process);
  }
};

VirtualGamepadDevice::VirtualGamepadDevice() = default;
VirtualGamepadDevice::~VirtualGamepadDevice() { Destroy(); }
bool VirtualGamepadDevice::ready() const { return session_ != nullptr; }
const std::string& VirtualGamepadDevice::error() const { return error_; }
const std::string& VirtualGamepadDevice::device_path() const { return path_; }

bool VirtualGamepadDevice::Fail(unsigned code, const char* message) {
  Destroy();
  code_ = code;
  error_ = message;
  return false;
}

bool VirtualGamepadDevice::Create() {
  Destroy();
  code_ = 0;
  error_.clear();
  if (DWORD status = UsbipDriverStatus())
    return Fail(status, "Check usbip-win2 and click Reconnect.");
  WSADATA data{};
  if (int error = WSAStartup(MAKEWORD(2, 2), &data))
    return Fail(error, "Winsock initialization failed.");
  session_ = std::make_unique<Session>();
  auto& s = *session_;
  if (DWORD error = s.Start())
    return Fail(error, "Cannot start viiper.exe. Extract the complete ZIP.");

  // 每个进程只创建一条总线和一个设备，核对固定版本服务返回的编号。
  auto deadline = GetTickCount64() + 5000;
  while (WaitForSingleObject(s.process, 100) == WAIT_TIMEOUT) {
    if (Request(s.api, "ping", 500).find("\"server\":\"VIIPER\"") != std::string::npos) {
      s.bus = Request(s.api, "bus/create 1", 1000) == "{\"busId\":1}\n";
      break;
    }
    if (GetTickCount64() >= deadline) break;
  }
  if (!s.bus) return Fail(ERROR_NOT_READY, "VIIPER server failed to start.");
  auto reply = Request(s.api, R"(bus/1/add {"type":"xbox360"})", 5000);
  if (reply.find("\"devId\":\"1\"") == std::string::npos ||
      reply.find("\"type\":\"xbox360\"") == std::string::npos)
    return Fail(ERROR_NOT_READY, "Xbox attach failed. Check usbip-win2 and reconnect.");
  constexpr char path[] = "bus/1/1";
  if (!s.stream.Connect(s.api) || !s.stream.Write(path, sizeof(path)))
    return Fail(ERROR_CONNECTION_ABORTED, "Cannot open VIIPER stream.");
  return true;
}

void VirtualGamepadDevice::Destroy() {
  if (!session_) return;
  session_.reset();
  WSACleanup();
}

bool VirtualGamepadDevice::SendState(const GamepadState& state) {
  if (!ready()) return false;
  if (!session_->stream.SendReport(state))
    return Fail(ERROR_CONNECTION_ABORTED, "VIIPER disconnected. Click Reconnect.");
  return true;
}
