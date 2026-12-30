#pragma once

#include "gamepad/virtual_gamepad.h"
#include <filesystem>
#include <map>
#include <optional>
#include <vector>

inline constexpr char kProfileSyntaxUrl[] =
    "https://github.com/niujiao1121/virtual_gamepad_linux/blob/main/docs/profiles.md";

struct Binding {
  std::string source, target, action = "axis";
  double scale = 1, deadzone = 0, value = 1;
  std::optional<double> minimum, maximum;
};

struct Profile {
  std::string name = "New profile", host = "127.0.0.1";
  int port = 9000, frequency = 50;
  bool virtual_output = true, network_output = false;
  std::string encoding = "ascii";
  std::string pattern = "{lx:.3f} {ly:.3f}";
  std::vector<std::pair<std::string, double>> variables;
  std::vector<Binding> bindings;
  static Profile New();
  void Validate() const;
  static Profile Load(const std::filesystem::path& path);
  void Save(const std::filesystem::path& path) const;
};

// 按键和扳机阈值变化需要保留，连续轴值则可以合并为最后一次采样。
unsigned ButtonMask(const GamepadState& state);
using Values = std::map<std::string, double>;

class MappingEngine {
 public:
  explicit MappingEngine(const Profile& profile);
  const Values& Update(const GamepadState& state);
 private:
  struct Rule {
    Binding binding;
    unsigned mask;
  };
  Values values_;
  std::vector<Rule> rules_;
  unsigned previous_ = 0;
};

class TextEncoder {
 public:
  explicit TextEncoder(const std::string& pattern);
  std::string Encode(const Values& values) const;
 private:
  struct Field {
    std::string literal, key;
    int precision = -1;
    bool plus = false, integer = false;
  };
  std::vector<Field> fields_;
};

inline constexpr const char* kEncodings[] = {
    "ascii", "csv", "tsv", "kv", "json", "msgpack", "cbor", "struct", "binary", "hex", "base64"};
std::string CompileStruct(const std::string& pattern, const Values& schema);
bool UsesBinaryLayout(const std::string& type);
std::string PacketPreview(const std::string& type, const std::string& packet);

// 每个发送线程独立编译一次布局，序号从零开始。预览使用独立实例。
class PacketEncoder {
 public:
  PacketEncoder(const Profile& profile, const Values& schema);
  std::string Encode(const Values& values);
 private:
  struct Field {
    std::string type, key;
    double constant = 0;
    int width = 0;
    bool little = true;
  };
  std::string type_;
  std::optional<TextEncoder> text_;
  std::vector<std::string> keys_;
  std::vector<Field> fields_;
  std::string checksum_;
  size_t offset_ = 0, start_ = 0, count_ = 0;
  int checksum_width_ = 0;
  bool checksum_little_ = true;
  unsigned sequence_ = 0;
  void ParseLayout(const std::string& layout, const Values& schema);
  std::string Pack(const Values& values) const;
};
