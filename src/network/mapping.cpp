#include "network/profile.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <set>

namespace {
const std::map<std::string, float GamepadState::*> axes = {
    {"LX", &GamepadState::lx}, {"LY", &GamepadState::ly},
    {"RX", &GamepadState::rx}, {"RY", &GamepadState::ry},
    {"LT", &GamepadState::lt}, {"RT", &GamepadState::rt}};
const std::pair<const char*, bool GamepadState::*> buttons[] = {
    {"A", &GamepadState::a}, {"B", &GamepadState::b}, {"X", &GamepadState::x},
    {"Y", &GamepadState::y}, {"LB", &GamepadState::lb}, {"RB", &GamepadState::rb},
    {"LS", &GamepadState::ls}, {"RS", &GamepadState::rs}, {"BACK", &GamepadState::back},
    {"START", &GamepadState::start}, {"GUIDE", &GamepadState::guide},
    {"DPAD_UP", &GamepadState::dpad_up}, {"DPAD_DOWN", &GamepadState::dpad_down},
    {"DPAD_LEFT", &GamepadState::dpad_left}, {"DPAD_RIGHT", &GamepadState::dpad_right}};
constexpr unsigned lt = 1u << std::size(buttons), rt = lt << 1;

unsigned Mask(const std::string& source) {
  unsigned mask = 0;
  for (size_t at = 0; ;) {
    const auto end = source.find('+', at);
    const auto key = source.substr(at, end - at);
    unsigned bit = key == "LT" ? lt : key == "RT" ? rt : 0;
    for (size_t i = 0; i < std::size(buttons); ++i)
      if (key == buttons[i].first) bit = 1u << i;
    if (!bit || (mask & bit)) throw std::runtime_error("Invalid button or combo: " + source);
    mask |= bit;
    if (end == std::string::npos) break;
    at = end + 1;
  }
  return mask;
}

void CheckName(const std::string& key) {
  if (key.empty() || key.size() > 48 || (key[0] >= '0' && key[0] <= '9') ||
      key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != std::string::npos)
    throw std::runtime_error("Invalid variable: " + key);
}

void CheckNumber(double x) {
  if (!std::isfinite(x) || std::abs(x) > 1e12)
    throw std::runtime_error("Number outside supported range");
}
}  // namespace

unsigned ButtonMask(const GamepadState& s) {
  unsigned mask = (s.lt >= 0.5f ? lt : 0) | (s.rt >= 0.5f ? rt : 0);
  for (size_t i = 0; i < std::size(buttons); ++i)
    if (s.*buttons[i].second) mask |= 1u << i;
  return mask;
}

MappingEngine::MappingEngine(const Profile& p) {
  std::set<std::string> sources, continuous, discrete;
  std::set<unsigned> masks;
  for (const auto& [key, value] : p.variables) {
    CheckName(key);
    CheckNumber(value);
    if (!values_.emplace(key, value).second) throw std::runtime_error("Duplicate variable: " + key);
  }
  for (const auto& b : p.bindings) {
    CheckName(b.target);
    if (!sources.insert(b.source).second) throw std::runtime_error("Duplicate input: " + b.source);
    for (double v : {b.scale, b.deadzone, b.value, b.minimum.value_or(0), b.maximum.value_or(0)})
      CheckNumber(v);
    if (b.minimum && b.maximum && *b.minimum > *b.maximum)
      throw std::runtime_error("Min exceeds max: " + b.source);
    unsigned mask = 0;
    if (b.action == "axis") {
      if (!axes.count(b.source) || b.deadzone < 0 || b.deadzone >= 1)
        throw std::runtime_error("Check axis/deadzone: " + b.source);
    } else {
      if (b.action != "set" && b.action != "increment" && b.action != "toggle" && b.action != "hold")
        throw std::runtime_error("Unknown action: " + b.action);
      mask = Mask(b.source);
      if (!masks.insert(mask).second) throw std::runtime_error("Duplicate combo: " + b.source);
    }
    if (b.action == "axis" || b.action == "hold") {
      if (discrete.count(b.target) || !continuous.insert(b.target).second)
        throw std::runtime_error("Conflicting outputs: " + b.target);
    } else {
      if (continuous.count(b.target)) throw std::runtime_error("Conflicting outputs: " + b.target);
      discrete.insert(b.target);
    }
    values_.try_emplace(b.target, 0);
    rules_.push_back({b, mask});
  }
  // TOML 表无顺序。先处理单键再处理组合，同长度组合按按键掩码降序执行。
  auto key_count = [](unsigned mask) {
    int count = 0;
    for (; mask; mask &= mask - 1) ++count;
    return count;
  };
  std::sort(rules_.begin(), rules_.end(), [&](const Rule& a, const Rule& b) {
    if (key_count(a.mask) != key_count(b.mask)) return key_count(a.mask) < key_count(b.mask);
    if (a.mask != b.mask) return a.mask > b.mask;
    return a.binding.source < b.binding.source;
  });
}

const Values& MappingEngine::Update(const GamepadState& s) {
  const unsigned now = ButtonMask(s);
  for (const auto& rule : rules_) {
    const auto& b = rule.binding;
    double& v = values_.at(b.target);
    const bool active = (now & rule.mask) == rule.mask;
    if (!rule.mask) {
      const double x = s.*axes.at(b.source);
      v = std::abs(x) < b.deadzone ? 0 : x * b.scale;
    } else if (b.action == "hold") {
      v = active ? b.value : 0;
    } else if (active && ((previous_ & rule.mask) != rule.mask ||
                          (b.action == "set" && (rule.mask & (rule.mask - 1))))) {
      if (b.action == "set") v = b.value;
      if (b.action == "increment") v += b.value;
      if (b.action == "toggle") v = v == 0 ? b.value : 0;
    } else continue;
    if (b.minimum) v = std::max(v, *b.minimum);
    if (b.maximum) v = std::min(v, *b.maximum);
    CheckNumber(v);
  }
  previous_ = now;
  return values_;
}

// 只解析变量与有限的数字格式，配置字符串永远不会作为 printf 格式执行。
TextEncoder::TextEncoder(const std::string& pattern) {
  if (pattern.empty() || pattern.size() > 4096) throw std::runtime_error("Template length must be 1..4096");
  for (unsigned char c : pattern)
    if (!c || c > 127) throw std::runtime_error("Template must be ASCII");
  std::string text;
  for (size_t i = 0; i < pattern.size();) {
    char c = pattern[i++];
    if ((c == '{' || c == '}') && i < pattern.size() && pattern[i] == c) {
      text += c;
      ++i;
    } else if (c == '{') {
      const auto end = pattern.find('}', i);
      if (end == std::string::npos) throw std::runtime_error("Missing }");
      const auto expr = pattern.substr(i, end - i);
      const auto colon = expr.find(':');
      Field f{text, expr.substr(0, colon)};
      CheckName(f.key);
      if (colon != std::string::npos) {
        auto fmt = expr.substr(colon + 1);
        if (!fmt.empty() && fmt.front() == '+') { f.plus = true; fmt.erase(0, 1); }
        if (fmt == "d") f.integer = true;
        else if (fmt.size() == 3 && fmt[0] == '.' && fmt[1] >= '0' && fmt[1] <= '9' && fmt[2] == 'f')
          f.precision = fmt[1] - '0';
        else throw std::runtime_error("Invalid format: " + expr);
      }
      fields_.push_back(f);
      text.clear();
      i = end + 1;
    } else if (c == '}') throw std::runtime_error("Unexpected }");
    else text += c;
  }
  fields_.push_back({text, ""});
}

std::string TextEncoder::Encode(const Values& values) const {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  for (const auto& f : fields_) {
    out << f.literal;
    if (f.key.empty()) continue;
    const auto it = values.find(f.key);
    if (it == values.end()) throw std::runtime_error("Unknown variable: " + f.key);
    const double v = it->second == 0 ? 0 : it->second;
    out << (f.plus ? std::showpos : std::noshowpos);
    if (f.integer) out << std::llround(v);
    else if (f.precision >= 0) out << std::fixed << std::setprecision(f.precision) << v;
    else out << std::defaultfloat << std::setprecision(12) << v;
  }
  return out.str();
}
