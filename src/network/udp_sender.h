#pragma once
#include "network/profile.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

struct SenderStats {
  bool running = false;
  uint64_t sent = 0, errors = 0;
  unsigned rate = 0;
  std::string error, packet;
  const char* status() const {
    if (!error.empty()) return "ERROR";
    return running ? "SENDING" : "STANDBY";
  }
};

class UdpSender {
 public:
  ~UdpSender() { Stop(); }
  void Start(const Profile& profile);
  void Submit(const GamepadState& state);
  void Stop();
  SenderStats Stats() const;
 private:
  void Run(Profile profile);
  using Clock = std::chrono::steady_clock;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::thread worker_;
  GamepadState latest_;
  std::deque<GamepadState> edges_;
  std::deque<Clock::time_point> successes_;
  SenderStats stats_;
};
