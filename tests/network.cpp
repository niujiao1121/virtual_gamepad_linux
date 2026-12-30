#include "network/udp_sender.h"
#include <arpa/inet.h>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace std::chrono_literals;
void Check(bool ok, const std::string& label) {
  if (!ok) throw std::runtime_error(label);
}

template<class Fn>
void Reject(Fn action) {
  try { action(); } catch (const std::exception&) { return; }
  throw std::runtime_error("Accepted invalid input");
}

// 仅构造测试用输入，不读取开发机上的设备配置。
Profile MappingSample() {
  Profile p;
  p.pattern = "CMD {vx:.3f} {vy:.3f} {wz:.3f} {height:.3f} {pitch:.3f} {roll:.3f} {mode} {gait}";
  p.variables = {{"height", .35}, {"mode", -1}, {"roll", 0}};
  auto axis = [&](const char* source, const char* target, double scale) {
    Binding b;
    b.source = source;
    b.target = target;
    b.scale = scale;
    b.deadzone = .05;
    p.bindings.push_back(b);
  };
  axis("LY", "vx", .5);
  axis("LX", "vy", -.5);
  axis("RX", "wz", -1);
  auto button = [&](const char* source, const char* target, const char* action, double value) {
    Binding b;
    b.source = source;
    b.target = target;
    b.action = action;
    b.value = value;
    p.bindings.push_back(b);
  };
  button("A", "mode", "set", 1);
  button("B", "mode", "set", 18);
  button("Y", "gait", "set", 1);
  button("RB", "pitch", "increment", .02);
  button("LB+RB", "mode", "set", 6);
  button("LT+RT", "mode", "set", 2);
  button("DPAD_UP", "height", "increment", .01);
  p.bindings.back().maximum = .5;
  return p;
}

void ProfileTests(const std::filesystem::path& directory) {
  auto p = MappingSample();
  p.network_output = true;
  p.virtual_output = false;
  auto path = directory / "sample.toml";
  p.Save(path);
  auto copy = Profile::Load(path);
  Check(copy.name == p.name && copy.pattern == p.pattern && !copy.virtual_output &&
        copy.network_output && copy.bindings.size() == p.bindings.size(), "profile round trip");
  p.port = 99999;
  Reject([&] { p.Save(path); });
  Check(Profile::Load(path).port == copy.port, "invalid draft overwrote original");
  for (auto host : {"127", "192.168.1.", "1..2.3", "000.1.2.3", "256.2.3.4"}) {
    p = copy;
    p.host = host;
    Reject([&] { p.Validate(); });
  }
  p = copy;
  p.frequency = 0;
  Reject([&] { p.Validate(); });
  p = copy;
  p.bindings.front().action = "unknown";
  Reject([&] { p.Validate(); });
  p = copy;
  p.bindings.push_back(p.bindings.front());
  Reject([&] { p.Validate(); });
  p = copy;
  for (auto format : {"{unknown}", "{vx:.9s}", "{vx", "}", "中文"}) {
    p.pattern = format;
    Reject([&] { p.Validate(); });
  }
  std::ofstream(path) << "name = [";
  Reject([&] { Profile::Load(path); });
}

void MappingTests() {
  auto p = MappingSample();
  MappingEngine engine(p);
  TextEncoder encoder(p.pattern);
  GamepadState s;
  Check(encoder.Encode(engine.Update(s)) == "CMD 0.000 0.000 0.000 0.350 0.000 0.000 -1 0", "idle");
  s.lx = 0.25f; s.ly = 0.8f; s.rx = 0.3f; s.a = true; s.dpad_up = true;
  auto frame = encoder.Encode(engine.Update(s));
  Check(frame == "CMD 0.400 -0.125 -0.300 0.360 0.000 0.000 1 0", frame);
  Check(encoder.Encode(engine.Update(s)) == frame, "held edge repeated");
  s = {}; s.rx = 0.02f; s.b = true; s.y = true; s.rb = true;
  Check(encoder.Encode(engine.Update(s)) == "CMD 0.000 0.000 0.000 0.360 0.020 0.000 18 1", "buttons");
  s.lb = true;
  Check(engine.Update(s).at("mode") == 6, "LB+RB");
  s = {}; s.lt = s.rt = 0.5f;
  Check(engine.Update(s).at("mode") == 2, "LT+RT");
  s.lb = s.rb = true;
  Check(engine.Update(s).at("mode") == 6, "LB+RB precedence");
  for (int i = 0; i < 60; ++i) {
    s.dpad_up = !s.dpad_up;
    engine.Update(s);
  }
  Check(engine.Update(s).at("height") == 0.5, "clamp");
  auto custom = Profile::New();
  Binding b;
  b.source = "A"; b.action = "toggle"; b.target = "flag";
  custom.bindings.push_back(b);
  MappingEngine toggle(custom);
  s = {}; s.a = true;
  Check(toggle.Update(s).at("flag") == 1 && toggle.Update(s).at("flag") == 1, "toggle on");
  toggle.Update({});
  Check(toggle.Update(s).at("flag") == 0, "toggle off");
  Check(TextEncoder("{{{a:+.2f}}} {b:d}").Encode({{"a", 1.5}, {"b", 2}}) == "{+1.50} 2", "precision");
}

void Loopback() {
  const int fd = socket(AF_INET, SOCK_DGRAM, 0);
  Check(fd >= 0, "socket");
  sockaddr_in local{};
  local.sin_family = AF_INET;
  local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof(local);
  Check(!bind(fd, reinterpret_cast<sockaddr*>(&local), len), "bind");
  Check(!getsockname(fd, reinterpret_cast<sockaddr*>(&local), &len), "getsockname");
  timeval timeout{1,0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  auto receive = [&] {
    char data[256];
    auto n = recv(fd, data, sizeof(data), 0);
    Check(n > 0, "UDP timed out");
    return std::string(data, n);
  };
  UdpSender sender;
  auto p = Profile::New();
  p.port = ntohs(local.sin_port);
  Binding b;
  b.source = "A"; b.action = "hold"; b.target = "pressed";
  p.bindings.push_back(b);
  p.pattern = "{pressed} {ly:.1f}";
  Reject([&] { sender.Start(p); });
  p.network_output = true;
  sender.Start(p);
  Check(receive() == "0 0.0", "initial packet");
  GamepadState s;
  s.a = true; s.ly = 0.5f;
  sender.Submit(s);
  s.a = false;
  sender.Submit(s);
  bool hit = false;
  for (int i = 0; i < 5 && !hit; ++i) hit = receive() == "1 0.5";
  Check(hit && receive() == "0 0.5", "short press/release");
  std::this_thread::sleep_for(1100ms);
  auto stats = sender.Stats();
  std::cout << "Loopback: " << stats.sent << " packets, " << stats.rate << " Hz\n";
  Check(stats.running && !stats.errors && stats.rate >= 40 && stats.rate <= 51, "rate");
  sender.Stop();
  char buf[256];
  while (recv(fd, buf, sizeof(buf), MSG_DONTWAIT) > 0) {}
  std::this_thread::sleep_for(80ms);
  Check(!sender.Stats().running && recv(fd, buf, sizeof(buf), MSG_DONTWAIT) < 0, "stop");
  p.host = "255.255.255.255"; // 未启用 SO_BROADCAST，内核应拒绝发送。
  sender.Start(p);
  std::this_thread::sleep_for(100ms);
  Check(sender.Stats().errors > 0 && sender.Stats().sent == 0, "send error");
  sender.Stop();
  p.host = "127.0.0.1";
  sender.Start(p);
  Check(receive() == "0 0.0" && sender.Stats().errors == 0, "restart");
  sender.Stop();
  while (recv(fd, buf, sizeof(buf), MSG_DONTWAIT) > 0) {}
  p.encoding = "binary";
  p.pattern = "u8:0 u16:@seq u8:255";
  sender.Start(p);
  Check(PacketPreview(p.encoding, receive()) == "00 00 00 FF", "binary zero bytes");
  Check(PacketPreview(p.encoding, receive()) == "00 01 00 FF", "binary sequence");
  sender.Stop();
  close(fd);
}
}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc == 2) Loopback();
    else {
      const auto dir = std::filesystem::temp_directory_path() / ("vgp-tests-" + std::to_string(getpid()));
      ProfileTests(dir);
      std::filesystem::remove(dir / "sample.toml");
      std::filesystem::remove(dir);
      MappingTests();
    }
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
