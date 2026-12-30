#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
#endif
#include "network/udp_sender.h"

namespace {
#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket invalid = INVALID_SOCKET;
int SocketError() { return WSAGetLastError(); }
#else
using Socket = int;
constexpr Socket invalid = -1;
int SocketError() { return errno; }
#endif

// 套接字只在发送线程使用和关闭。非阻塞发送避免停止时等待网络。
struct Datagram {
  Socket fd = invalid;
  sockaddr_in address{};
  Datagram() {
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) throw std::runtime_error("Winsock initialization failed");
#endif
  }
  ~Datagram() {
#ifdef _WIN32
    if (fd != invalid) closesocket(fd);
    WSACleanup();
#else
    if (fd != invalid) close(fd);
#endif
  }
  void Open(const Profile& profile) {
    address.sin_family = AF_INET;
    address.sin_port = htons(profile.port);
    if (inet_pton(AF_INET, profile.host.c_str(), &address.sin_addr) != 1)
      throw std::runtime_error("Invalid IPv4 address");
    fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == invalid) throw std::runtime_error("Socket error " + std::to_string(SocketError()));
#ifdef _WIN32
    u_long nonblocking = 1;
    if (ioctlsocket(fd, FIONBIO, &nonblocking)) throw std::runtime_error("Cannot configure socket");
#endif
  }
  bool Send(const std::string& data) const {
#ifdef _WIN32
    constexpr int flags = 0;
#else
    constexpr int flags = MSG_DONTWAIT;
#endif
    const auto n = sendto(fd, data.data(), static_cast<int>(data.size()), flags,
                          reinterpret_cast<const sockaddr*>(&address), sizeof(address));
    return n >= 0 && static_cast<size_t>(n) == data.size();
  }
};
}  // namespace

void UdpSender::Start(const Profile& profile) {
  profile.Validate();
  if (!profile.network_output) throw std::runtime_error("Enable network output first");
  Stop();
  std::lock_guard<std::mutex> lock(mutex_);
  stats_ = {};
  latest_ = {};
  worker_ = std::thread(&UdpSender::Run, this, profile);
  stats_.running = true;
}

void UdpSender::Stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stats_.running = false;
    edges_.clear();
    successes_.clear();
  }
  wake_.notify_one();
  if (worker_.joinable()) worker_.join();
  std::lock_guard<std::mutex> lock(mutex_);
  stats_ = {};
  successes_.clear();
}

void UdpSender::Submit(const GamepadState& state) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!stats_.running) return;
  if (ButtonMask(latest_) != ButtonMask(state)) {
    // 不能无限积累旧操作。队列满时停止，等待用户重新启动。
    if (edges_.size() >= 32) {
      stats_.running = false;
      ++stats_.errors;
      stats_.error = "Input backlog. Increase send rate and restart.";
      wake_.notify_one();
      return;
    }
    edges_.push_back(state);
  }
  latest_ = state;
}

SenderStats UdpSender::Stats() const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto result = stats_;
  const auto cutoff = Clock::now() - std::chrono::seconds(1);
  for (auto t : successes_) if (t > cutoff) ++result.rate;
  return result;
}

void UdpSender::Run(Profile p) {
  try {
    Datagram socket;
    socket.Open(p);
    MappingEngine engine(p);
    PacketEncoder encoder(p, engine.Update({}));
    const auto interval = std::chrono::nanoseconds(1000000000 / p.frequency);
    auto next = Clock::now();
    std::unique_lock<std::mutex> lock(mutex_);
    while (!wake_.wait_until(lock, next, [&] { return !stats_.running; })) {
      GamepadState sample = latest_;
      // 每周期消费一个按键边沿，摇杆始终用最新值，短按至少保留一帧。
      if (!edges_.empty()) {
        sample = edges_.front();
        edges_.pop_front();
        sample.lx = latest_.lx; sample.ly = latest_.ly;
        sample.rx = latest_.rx; sample.ry = latest_.ry;
      }
      lock.unlock();
      auto packet = encoder.Encode(engine.Update(sample));
      const bool ok = socket.Send(packet);
      int error = ok ? 0 : SocketError();
      auto now = Clock::now();
      lock.lock();
      if (!stats_.running) return;
      stats_.packet = std::move(packet);
      if (ok) {
        ++stats_.sent;
        stats_.error.clear();
        successes_.push_back(now);
        while (successes_.front() <= now - std::chrono::seconds(1)) successes_.pop_front();
      } else {
        ++stats_.errors;
        stats_.error = "UDP send error " + std::to_string(error);
      }
      next += interval;
      if (next <= now) next = now + interval;
    }
  } catch (const std::exception& e) {
    std::lock_guard<std::mutex> lock(mutex_);
    stats_.running = false;
    ++stats_.errors;
    stats_.error = e.what();
  }
}
