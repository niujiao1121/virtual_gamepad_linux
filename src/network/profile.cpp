#include <algorithm>
#include "network/profile.h"
#include <toml.hpp>
#include <fstream>
#include <iomanip>
#include <cctype>
#include <random>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
using Path = std::filesystem::path;

template<class T>
T Read(const toml::table& t, const char* key) {
  if (auto value = t[key].value<T>()) {
    if constexpr (std::is_same_v<T, int>) {
      if (!t[key].is_integer()) throw std::runtime_error(std::string("Expected integer: ") + key);
    }
    return *value;
  }
  throw std::runtime_error(std::string("Missing or invalid field: ") + key);
}

void CheckKeys(const toml::table& t, std::initializer_list<std::string_view> allowed) {
  for (const auto& [key, node] : t)
    if (std::find(allowed.begin(), allowed.end(), key.str()) == allowed.end())
      throw std::runtime_error("Unknown field: " + std::string(key.str()));
}

const toml::table& Table(const toml::table& t, const char* key) {
  if (auto* table = t[key].as_table()) return *table;
  throw std::runtime_error(std::string("Expected table: ") + key);
}

Profile Parse(std::string_view input) {
  auto root = toml::parse(input);
  CheckKeys(root, {"version","name","output","transport","encoding","mapping","variables"});
  if (Read<int>(root, "version") != 1) throw std::runtime_error("Unsupported profile version");
  Profile p;
  p.name = Read<std::string>(root, "name");
  if (root.contains("output")) {
    const auto& output = Table(root, "output");
    CheckKeys(output, {"virtual_gamepad","network"});
    p.virtual_output = Read<bool>(output, "virtual_gamepad");
    p.network_output = Read<bool>(output, "network");
  }
  const auto& net = Table(root, "transport");
  CheckKeys(net, {"protocol","host","port","frequency"});
  if (Read<std::string>(net, "protocol") != "udp") throw std::runtime_error("Only UDP is supported");
  p.host = Read<std::string>(net, "host");
  p.port = Read<int>(net, "port");
  p.frequency = Read<int>(net, "frequency");
  const auto& enc = Table(root, "encoding");
  p.encoding = Read<std::string>(enc, "type");
  if (p.encoding == "struct") {
    auto spec = enc;
    spec.erase("type");
    std::ostringstream text;
    text << spec;
    p.pattern = text.str();
  } else {
    CheckKeys(enc, {"type","template"});
    p.pattern = enc.contains("template") ? Read<std::string>(enc, "template") : "";
  }
  if (root.contains("variables")) {
    const auto& vars = Table(root, "variables");
    for (const auto& [key, node] : vars) {
      auto value = node.value<double>();
      if (!value) throw std::runtime_error("Expected number: " + std::string(key.str()));
      p.variables.emplace_back(key.str(), *value);
    }
  }
  if (root.contains("mapping")) {
    for (const auto& [key, node] : Table(root, "mapping")) {
      if (!node.is_table()) throw std::runtime_error("Invalid mapping table");
      const auto& rule = *node.as_table();
      Binding b;
      b.source = key.str();
      b.target = Read<std::string>(rule, "target");
      if (rule.contains("action")) b.action = Read<std::string>(rule, "action");
      if (b.action == "axis") {
        CheckKeys(rule, {"target","action","scale","deadzone","min","max"});
        if (rule.contains("scale")) b.scale = Read<double>(rule, "scale");
        if (rule.contains("deadzone")) b.deadzone = Read<double>(rule, "deadzone");
      } else {
        CheckKeys(rule, {"target","action","value","min","max"});
        if (rule.contains("value")) b.value = Read<double>(rule, "value");
        else if (b.action == "set" || b.action == "increment") throw std::runtime_error("Missing value: " + b.source);
      }
      if (rule.contains("min")) b.minimum = Read<double>(rule, "min");
      if (rule.contains("max")) b.maximum = Read<double>(rule, "max");
      p.bindings.push_back(b);
    }
  }
  p.Validate();
  return p;
}
}  // namespace

// 先确定三个区段的长度，再把字段编译到已有二进制编码器，发送时不解析 TOML。
std::string CompileStruct(const std::string& pattern, const Values& schema) {
  auto root = toml::parse(pattern);
  CheckKeys(root, {"endian", "size", "header", "payload", "footer"});
  auto endian = root.contains("endian") ? Read<std::string>(root, "endian") : "little";
  if (endian != "little" && endian != "big") throw std::runtime_error("Expected little or big endian");
  struct Section {
    std::string name, order;
    std::vector<std::string> types;
    int offset, length = 0;
  };
  static const std::map<char, std::string> codes = {
      {'b',"i8"},{'B',"u8"},{'h',"i16"},{'H',"u16"},{'i',"i32"},{'I',"u32"},
      {'l',"i32"},{'L',"u32"},{'f',"f32"},{'d',"f64"},{'x',"x"}};
  std::vector<Section> sections;
  int total = 0;
  for (const char* name : {"header", "payload", "footer"}) {
    if (!root.contains(name) && std::string_view(name) != "payload") continue;
    const auto& table = Table(root, name);
    CheckKeys(table, {"format", "values"});
    const auto fmt = Read<std::string>(table, "format");
    Section section{name, endian == "little" ? "le" : "be", {}, total};
    size_t i = 0;
    if (!fmt.empty() && (fmt[0] == '<' || fmt[0] == '>' || fmt[0] == '!')) {
      section.order = fmt[0] == '<' ? "le" : "be";
      ++i;
    }
    while (i < fmt.size()) {
      if (std::isspace(static_cast<unsigned char>(fmt[i]))) { ++i; continue; }
      const size_t start = i;
      int repeat = 0;
      while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') {
        repeat = repeat * 10 + (fmt[i++] - '0');
        if (repeat > 4096) throw std::runtime_error("Struct repeat exceeds 4096");
      }
      if (start == i) repeat = 1;
      if (i == fmt.size() || !codes.count(fmt[i]))
        throw std::runtime_error(section.name + ": unsupported struct format near " + fmt.substr(start));
      const auto& type = codes.at(fmt[i++]);
      const int width = type == "x" ? 1 : std::stoi(type.substr(1)) / 8;
      total += width * repeat;
      if (total > 4096) throw std::runtime_error("Struct exceeds 4096 bytes");
      section.types.insert(section.types.end(), repeat, type);
    }
    section.length = total - section.offset;
    if (!section.length) throw std::runtime_error(section.name + ": empty section");
    sections.push_back(std::move(section));
  }
  if (root.contains("size") && Read<int>(root, "size") != total)
    throw std::runtime_error("Struct size mismatch, calculated " + std::to_string(total) + " bytes");

  std::ostringstream layout;
  layout.imbue(std::locale::classic());
  layout << std::setprecision(17);
  for (const auto& section : sections) {
    const auto* args = Table(root, section.name.c_str())["values"].as_array();
    if (!args || args->size() != section.types.size() - std::count(section.types.begin(), section.types.end(), "x"))
      throw std::runtime_error(section.name + ": values count does not match format");
    layout << section.order << ' ';
    size_t index = 0;
    for (const auto& type : section.types) {
      if (type == "x") { layout << "u8:0 "; continue; }
      const auto& arg = args->at(index++);
      if (arg.is_number()) {
        const auto value = arg.value<double>();
        if (!value) throw std::runtime_error("Struct number out of range");
        layout << type << ':' << *value << ' ';
        continue;
      }
      if (!arg.is_string()) throw std::runtime_error("Expected a number or field name");
      auto key = *arg.value<std::string>();
      if (key == "sequence" && schema.count(key))
        throw std::runtime_error("Rename variable: sequence is reserved in struct");
      if (key == "sequence") layout << type << ":@seq ";
      else if (schema.count(key)) layout << type << ':' << key << ' ';
      else {
        // 仅允许已知函数和显式区段名，不执行配置文件中的任意表达式。
        const auto pos = key.find('(');
        const auto func = key.substr(0, pos);
        const auto target = std::find_if(sections.begin(), sections.end(), [&](const Section& s) {
          return key == func + "(" + s.name + ")";
        });
        if (target == sections.end()) throw std::runtime_error("Unknown struct field: " + key);
        if (func == "length") {
          if (type[0] != 'u') throw std::runtime_error("length needs an unsigned integer");
          layout << type << ':' << target->length << ' ';
        } else {
          static const std::map<std::string, std::string> checks = {
              {"xor8","u8"},{"sum8","u8"},{"sum16","u16"},{"modbus","u16"},{"crc32","u32"}};
          if (!checks.count(func) || type != checks.at(func))
            throw std::runtime_error("Invalid checksum or field width: " + key);
          layout << func << ':' << target->offset << ':' << target->length << ' ';
        }
      }
    }
  }
  return layout.str();
}

Profile Profile::New() {
  Profile p;
  for (auto key : {"LX", "LY"}) {
    Binding b;
    b.source = key;
    b.target = b.source == "LX" ? "lx" : "ly";
    p.bindings.push_back(b);
  }
  return p;
}

void Profile::Validate() const {
  if (name.empty() || name.size() > 128 || name.find('\0') != std::string::npos)
    throw std::runtime_error("Profile name must be 1..128 bytes");
  if (port < 1 || port > 65535) throw std::runtime_error("Port must be 1..65535");
  if (frequency < 1 || frequency > 500) throw std::runtime_error("Rate must be 1..500 Hz");
  if (host.size() > 15 || host.empty() || host.back() == '.' ||
      host.find_first_not_of("0123456789.") != std::string::npos)
    throw std::runtime_error("Invalid IPv4 address");
  std::istringstream ip(host);
  std::string part;
  int count = 0;
  while (std::getline(ip, part, '.')) {
    if (part.empty() || part.size() > 3 || (part.size() > 1 && part[0] == '0') || std::stoi(part) > 255)
      throw std::runtime_error("Invalid IPv4 address");
    ++count;
  }
  if (count != 4) throw std::runtime_error("Expected four IPv4 octets");
  MappingEngine engine(*this);
  const auto& neutral = engine.Update({});
  PacketEncoder(*this, neutral).Encode(neutral);
}

Profile Profile::Load(const Path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("Cannot open profile");
  std::string input(256 * 1024 + 1, '\0');
  file.read(input.data(), input.size());
  if (file.bad() || file.gcount() == static_cast<std::streamsize>(input.size()))
    throw std::runtime_error("Read failed or profile exceeds 256 KiB");
  input.resize(file.gcount());
  try {
    return Parse(input);
  } catch (const toml::parse_error& e) {
    throw std::runtime_error("TOML line " + std::to_string(e.source().begin.line) + ": " + std::string(e.description()));
  }
}

void Profile::Save(const Path& path) const {
  Validate();
  auto spec = encoding == "struct" ? toml::parse(pattern) : toml::table{{"template", pattern}};
  spec.insert("type", encoding);
  toml::table root{
      {"version", 1}, {"name", name},
      {"output", toml::table{{"network",network_output},{"virtual_gamepad",virtual_output}}},
      {"transport", toml::table{{"protocol","udp"},{"host",host},{"port",port},{"frequency",frequency}}},
      {"encoding", std::move(spec)}};
  toml::table vars, rules;
  for (const auto& [k, v] : variables) vars.insert(k, v);
  for (const auto& b : bindings) {
    toml::table rule{{"target", b.target},{"action", b.action}};
    if (b.action == "axis") {
      rule.insert("scale", b.scale);
      rule.insert("deadzone", b.deadzone);
    } else rule.insert("value", b.value);
    if (b.minimum) rule.insert("min", *b.minimum);
    if (b.maximum) rule.insert("max", *b.maximum);
    rules.insert(b.source, std::move(rule));
  }
  root.insert("variables", std::move(vars));
  root.insert("mapping", std::move(rules));
  // 同目录写临时文件，成功关闭并校验后再替换原文件。
  if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
  Path tmp = path;
  tmp += "." + std::to_string(std::random_device{}()) + ".tmp";
  struct Cleanup {
    const Path& path;
    ~Cleanup() {
      std::error_code ignored;
      std::filesystem::remove(path, ignored);
    }
  } cleanup{tmp};
  std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
  out << "# Profile syntax: " << kProfileSyntaxUrl << '\n' << root << '\n';
  out.close();
  if (!out) throw std::runtime_error("Cannot write profile");
  Load(tmp);
#ifdef _WIN32
  if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
    throw std::runtime_error("Cannot replace profile");
#else
  std::filesystem::rename(tmp, path);
#endif
}
