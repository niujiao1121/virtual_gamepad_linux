#pragma once
#include "network/udp_sender.h"

// 运行配置与菜单草稿分离，取消编辑不会改变正在使用的配置。
class SettingsPanel {
 public:
  explicit SettingsPanel(std::filesystem::path root);
  bool open() const { return open_; }
  const Profile& active() const { return active_; }
  void Toggle();
  void NetworkOnly() { active_.virtual_output = false; active_.network_output = true; }
  void Draw();
  SenderStats stats() const { return sender.Stats(); }
  void Submit(const GamepadState& state);
  void Stop() { sender.Stop(); }
 private:
  UdpSender sender;
  void Apply();
  void General();
  void TransmissionControl();
  void Mapping();
  void Profiles();
  void RefreshFiles();
  void Load(Profile profile, std::filesystem::path source);
  std::filesystem::path FilePath() const;
  std::filesystem::path root_, source_, applied_source_;
  std::vector<std::string> files_;
  Profile active_ = Profile::New(), draft_;
  std::map<std::string, std::string> templates_;
  GamepadState preview_;
  bool open_ = false;
  std::string filename_, message_, startup_error_;
};
