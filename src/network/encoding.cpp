#include "network/profile.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>

namespace {
using std::string;
using std::runtime_error;

// 显式写入字节顺序，避免依赖宿主机的结构体对齐和端序。
void Append(string& out, uint64_t bits, int width, bool little = false) {
  for (int i = 0; i < width; ++i) {
    const int shift = 8 * (little ? i : width - 1 - i);
    out.push_back(static_cast<char>((bits >> shift) & 255));
  }
}

template<class T, class U>
U Bits(T value) {
  static_assert(sizeof(T) == sizeof(U) && std::numeric_limits<T>::is_iec559);
  U bits;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

string Hex(const string& raw, bool spaces) {
  constexpr char digits[] = "0123456789ABCDEF";
  string out;
  for (unsigned char byte : raw) {
    if (spaces && !out.empty()) out += ' ';
    out += digits[byte >> 4];
    out += digits[byte & 15];
  }
  return out;
}

string Base64(const string& raw) {
  constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  string out;
  unsigned bits = 0, left = 0;
  for (unsigned char byte : raw) {
    bits = (bits << 8) | byte;
    left += 8;
    while (left >= 6) {
      left -= 6;
      out += alphabet[(bits >> left) & 63];
    }
  }
  if (left) out += alphabet[(bits << (6 - left)) & 63];
  while (out.size() % 4) out += '=';
  return out;
}

unsigned Number(const string& token) {
  unsigned n{};
  auto result = std::from_chars(token.data(), token.data() + token.size(), n);
  if (result.ec != std::errc{} || result.ptr != token.data() + token.size())
    throw runtime_error("Invalid byte range: " + token);
  return n;
}

double Constant(const string& token) {
  if (token.rfind("0x", 0) == 0) {
    unsigned n{};
    auto result = std::from_chars(token.data()+2, token.data()+token.size(), n, 16);
    if (result.ec == std::errc{} && result.ptr == token.data()+token.size()) return n;
  } else {
    std::istringstream input(token);
    input.imbue(std::locale::classic());
    double n;
    if ((input >> n) && input.eof() && std::isfinite(n)) return n;
  }
  throw runtime_error("Unknown variable or invalid constant: " + token);
}

uint32_t Checksum(const string& name, std::string_view bytes) {
  uint32_t result = name == "crc32" ? 0xffffffffu : name == "modbus" ? 0xffffu : 0;
  for (unsigned char byte : bytes) {
    if (name == "sum8" || name == "sum16") result += byte;
    else {
      result ^= byte;
      if (name == "xor8") continue;
      const uint32_t poly = name == "modbus" ? 0xa001u : 0xedb88320u;
      for (int i = 0; i < 8; ++i) result = (result >> 1) ^ ((result & 1) ? poly : 0);
    }
  }
  return name == "crc32" ? ~result : result;
}

// 结构化编码使用变量名作为键，数值按 IEEE 754 双精度写入。
void MapLength(string& out, bool cbor, bool key, size_t count) {
  if (cbor) {
    const int base = key ? 0x60 : 0xa0;
    if (count < 24) Append(out, base + count, 1);
    else {
      Append(out, base + (count < 256 ? 24 : 25), 1);
      Append(out, count, count < 256 ? 1 : 2);
    }
  } else if (count < (key ? 32u : 16u)) Append(out, (key ? 0xa0 : 0x80) + count, 1);
  else {
    Append(out, key ? 0xd9 : 0xde, 1);
    Append(out, count, key ? 1 : 2);
  }
}
}  // namespace

bool UsesBinaryLayout(const string& type) {
  return type == "struct" || type == "binary" || type == "hex" || type == "base64";
}

string PacketPreview(const string& type, const string& packet) {
  if (type == "struct" || type == "binary" || type == "msgpack" || type == "cbor") return Hex(packet, true);
  return packet;
}

PacketEncoder::PacketEncoder(const Profile& p, const Values& schema) : type_(p.encoding) {
  if (std::find(std::begin(kEncodings), std::end(kEncodings), type_) == std::end(kEncodings))
    throw runtime_error("Unsupported encoding: " + type_);
  if (p.pattern.size() > 4096 || p.pattern.find('\0') != string::npos)
    throw runtime_error("Invalid template or over 4096 bytes");
  if (type_ == "ascii") {
    text_.emplace(p.pattern);
  } else if (UsesBinaryLayout(type_)) {
    ParseLayout(type_ == "struct" ? CompileStruct(p.pattern, schema) : p.pattern, schema);
  } else {
    std::istringstream input(p.pattern);
    std::set<string> used;
    for (string key; input >> key;) {
      if (!schema.count(key)) throw runtime_error("Unknown variable: " + key);
      if (!used.insert(key).second) throw runtime_error("Duplicate field: " + key);
      keys_.push_back(key);
    }
    if (keys_.empty())
      for (const auto& entry : schema) keys_.push_back(entry.first);
    if (keys_.empty() || keys_.size() > 512) throw runtime_error("Expected 1..512 fields");
  }
}

void PacketEncoder::ParseLayout(const string& layout, const Values& schema) {
  static const std::map<string, int> sizes = {
      {"u8",1},{"i8",1},{"u16",2},{"i16",2},{"u32",4},{"i32",4},{"f32",4},{"f64",8}};
  static const std::map<string, int> checks = {
      {"sum8",1},{"xor8",1},{"sum16",2},{"modbus",2},{"crc32",4}};
  bool little = true;
  size_t length = 0;
  std::istringstream input(layout);
  for (string word; input >> word;) {
    if (word == "le" || word == "be") {
      little = word == "le";
      continue;
    }
    auto colon = word.find(':');
    if (colon == string::npos) throw runtime_error("Expected type:value, got " + word);
    string type = word.substr(0, colon), arg = word.substr(colon + 1);
    if (checks.count(type)) {
      auto sep = arg.find(':');
      if (!checksum_.empty() || sep == string::npos)
        throw runtime_error("Use one checksum, e.g. sum16:0:4");
      start_ = Number(arg.substr(0, sep));
      count_ = Number(arg.substr(sep+1));
      checksum_ = type;
      offset_ = length;
      checksum_little_ = little;
      checksum_width_ = checks.at(type);
      length += checksum_width_;
      continue;
    }
    if (!sizes.count(type)) throw runtime_error("Unknown field type: " + type);
    Field f{type, arg, 0, sizes.at(type), little};
    if (arg == "@seq") {
      if (type[0] != 'u') throw runtime_error("@seq needs u8, u16 or u32");
    } else if (!schema.count(arg)) {
      f.constant = Constant(arg);
      f.key.clear();
    }
    length += f.width;
    fields_.push_back(f);
  }
  if (fields_.empty()) throw runtime_error("Binary layout needs at least one field");
  if (!checksum_.empty() && (!count_ || start_ > length || count_ > length - start_ ||
      (start_ < offset_ + checksum_width_ && start_ + count_ > offset_)))
    throw runtime_error("Checksum range outside packet or overlaps checksum");
}

string PacketEncoder::Pack(const Values& values) const {
  string out;
  for (const auto& f : fields_) {
    if (f.key == "@seq") {
      Append(out, sequence_, f.width, f.little);
      continue;
    }
    const double n = f.key.empty() ? f.constant : values.at(f.key);
    uint64_t bits;
    if (f.type == "f32") {
      if (std::abs(n) > std::numeric_limits<float>::max()) throw runtime_error("f32 overflow");
      bits = Bits<float,uint32_t>(static_cast<float>(n));
    } else if (f.type == "f64") bits = Bits<double,uint64_t>(n);
    else {
      const double rounded = std::round(n);
      const int64_t range = int64_t{1} << (8 * f.width - (f.type[0] == 'i'));
      if (rounded < (f.type[0] == 'i' ? -range : 0) || rounded >= range)
        throw runtime_error("Out of range for " + f.type + ": " + (f.key.empty() ? std::to_string(n) : f.key));
      bits = static_cast<int64_t>(rounded);
    }
    Append(out, bits, f.width, f.little);
  }
  if (!checksum_.empty()) {
    // 先为校验预留空间，允许覆盖其后的负载。
    out.insert(offset_, checksum_width_, '\0');
    const auto value = Checksum(checksum_, std::string_view(out).substr(start_, count_));
    string bytes;
    Append(bytes, value, checksum_width_, checksum_little_);
    out.replace(offset_, checksum_width_, bytes);
  }
  if (type_ == "hex") return Hex(out, false);
  if (type_ == "base64") return Base64(out);
  return out;
}

string PacketEncoder::Encode(const Values& values) {
  if (text_) return text_->Encode(values);
  if (UsesBinaryLayout(type_)) {
    auto out = Pack(values);
    ++sequence_;
    return out;
  }
  if (type_ == "msgpack" || type_ == "cbor") {
    string out;
    const bool cbor = type_ == "cbor";
    MapLength(out, cbor, false, keys_.size());
    for (const auto& key : keys_) {
      MapLength(out, cbor, true, key.size());
      out += key;
      Append(out, cbor ? 0xfb : 0xcb, 1);
      Append(out, Bits<double,uint64_t>(values.at(key)), 8);
    }
    return out;
  }
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(12);
  if (type_ == "json") out << '{';
  for (size_t i = 0; i < keys_.size(); ++i) {
    const auto& key = keys_[i];
    if (i) out << (type_ == "kv" ? ' ' : type_ == "tsv" ? '\t' : ',');
    if (type_ == "json") out << '"' << key << "\":";
    if (type_ == "kv") out << key << '=';
    const auto n = values.at(key);
    out << (n == 0 ? 0 : n);
  }
  if (type_ == "json") out << '}';
  return out.str();
}
