#include "network/profile.h"
#include <unistd.h>
#include <stdexcept>

namespace {
void Check(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

void Reject(Profile p, const std::string& layout) {
  p.pattern = layout;
  try { p.Validate(); } catch (const std::exception&) { return; }
  throw std::runtime_error("Accepted invalid layout: " + layout);
}

void Formats() {
  Profile p;
  p.variables = {{"a",1.5},{"b",-2}};
  const Values values(p.variables.begin(), p.variables.end());
  const auto path = std::filesystem::temp_directory_path() /
                    ("vgp-encoding-" + std::to_string(getpid()) + ".toml");
  auto test = [&](std::string type, std::string pattern, const std::string& expected) {
    p.encoding = type;
    p.pattern = pattern;
    p.Save(path);
    auto saved = Profile::Load(path);
    Check(saved.pattern == pattern && saved.encoding == type, "round trip " + type);
    auto packet = PacketEncoder(saved, values).Encode(values);
    auto actual = PacketPreview(type, packet);
    Check(expected == actual, type + " got " + actual);
  };
  test("ascii", "{a} {b}", "1.5 -2");
  test("csv", "b a", "-2,1.5");
  test("tsv", "", "1.5\t-2");
  test("kv", "a b", "a=1.5 b=-2");
  test("json", "b a", R"({"b":-2,"a":1.5})");
  test("msgpack", "a", "81 A1 61 CB 3F F8 00 00 00 00 00 00");
  test("cbor", "b", "A1 61 62 FB C0 00 00 00 00 00 00 00");
  test("base64", "u8:0 u8:255", "AP8=");
  test("base64", "u8:255", "/w==");
  test("base64", "u8:0 u8:255 u8:255", "AP//");
  test("binary", "i8:b u8:a le i16:-1000 be u16:0xABCD f32:a",
       "FE 02 18 FC AB CD 3F C0 00 00");
  test("hex", "le i32:-2 be u32:4294967295 f64:b", "FEFFFFFFFFFFFFFFC000000000000000");
  test("hex", "u8:1 sum16:3:2 u8:255 u8:1", "010001FF01");
  test("hex", "u8:255 u8:2 sum8:0:2", "FF0201");
  test("hex", "u8:255 u8:2 xor8:0:2", "FF02FD");
  const std::string digits = "be u8:49 u8:50 u8:51 u8:52 u8:53 u8:54 u8:55 u8:56 u8:57 ";
  test("hex", digits+"modbus:0:9", "3132333435363738394B37");
  test("hex", digits+"crc32:0:9", "313233343536373839CBF43926");
  p.pattern = "u8:@seq be u16:@seq";
  PacketEncoder encoder(p, values);
  for (int i = 0; i < 256; ++i) encoder.Encode(values);
  Check(encoder.Encode(values) == "000100", "sequence wrap");
  for (auto layout : {"", "le", "i8:128", "u8:-1", "i16:@seq", "i32:missing", "u8:1x",
                      "u8:1 sum16:0:2", "u8:1 sum8:2:1", "u8:1 xor8:0:1 sum8:0:1",
                      "u8:1 sum8:0:0", "u8:1 sum8:-1:1", "f32:1e40", "u64:1"})
    Reject(p, layout);
  p.encoding = "json";
  Reject(p, "a a");
  Reject(p, "missing");
  p.encoding = "unknown";
  Reject(p, "");
  std::filesystem::remove(path);
}

void StructFormats() {
  Profile p = Profile::New();
  p.encoding = "struct";
  auto encode = [&](const std::string& pattern) {
    p.pattern = pattern;
    p.Validate();
    const Values v{{"lx",1.5},{"ly",-2}};
    return PacketPreview(p.encoding, PacketEncoder(p,v).Encode(v));
  };
  const std::string payload = "[payload]\nformat='>2h2x'\nvalues=[-2, 0x1234]\n";
  Check(encode("size=9\n[header]\nformat='B'\nvalues=['length(payload)']\n" + payload +
               "[footer]\nformat='H'\nvalues=['sum16(payload)']") ==
        "06 FF FE 12 34 00 00 43 02", "named sections and padding");
  Check(encode("endian='big'\n[payload]\nformat='bB iI'\nvalues=[-128,255,-2,4294967295]") ==
        "80 FF FF FF FF FE FF FF FF FF", "integer bounds");
  Check(encode("[payload]\nformat='<f d'\nvalues=['lx','ly']") ==
        "00 00 C0 3F 00 00 00 00 00 00 00 C0", "floating point");
  Check(encode("[payload]\nformat='!lL'\nvalues=[-2,123]") ==
        "FF FF FF FE 00 00 00 7B", "network endian");
  for (auto spec : {"size=7\n", "endian='native'\n", "typo=1\n",
                    "[header]\nformat='B'\nvalues=['sum16(payload)']\n",
                    "[header]\nformat='H'\nvalues=['length(missing)']\n",
                    "[header]\nformat='h'\nvalues=['sequence']\n"})
    Reject(p, spec + payload);
  for (auto spec : {"format='I'\nvalues=[]", "format='H'\nvalues=[1,2]",
                    "format='2x'\nvalues=[1]", "format='4097B'\nvalues=[]",
                    "format='H'\nvalues=['sum16(payload)']", "format='B'\nvalues=['bad']",
                    "format='@i'\nvalues=[1]", "format='f'\nvalues=[nan]",
                    "format='2'\nvalues=[1]", "format='B'\nvalues=[256]"})
    Reject(p, std::string("[payload]\n") + spec);
}

void GamepadRoundTrip() {
  // 通用按键、扳机和摇杆组合，验证配置读写及分段编码。
  Profile p;
  p.encoding = "struct";
  p.pattern = R"toml(
size = 20
[header]
format = "B3H"
values = [0xAA, "length(payload)", "sequence", "sum16(payload)"]
[payload]
format = "5B4h"
values = ["A", "RB", "RS", "LT", "RT", "LX", "LY", "RX", "RY"]
)toml";
  for (auto key : {"RB", "RT", "LT", "A", "RS"}) {
    Binding b;
    b.source = b.target = key;
    b.action = "hold";
    p.bindings.push_back(b);
  }
  for (auto key : {"LX", "LY", "RX", "RY"}) {
    Binding b;
    b.source = b.target = key;
    b.scale = 1000;
    p.bindings.push_back(b);
  }
  const auto path = std::filesystem::temp_directory_path() /
                    ("vgp-struct-" + std::to_string(getpid()) + ".toml");
  p.Save(path);
  p = Profile::Load(path);
  std::filesystem::remove(path);
  MappingEngine engine(p);
  PacketEncoder encoder(p, engine.Update({}));
  auto raw = encoder.Encode(engine.Update({}));
  Check(raw.size() == 20 && raw.substr(7) == std::string(13, 0), "neutral frame");
  GamepadState s{};
  s.a = true; s.rb = true; s.lt = .5f; s.rt = .49f; s.rs = true;
  s.lx = -1; s.ly = .5f; s.rx = 1; s.ry = -.25f;
  raw = encoder.Encode(engine.Update(s));
  unsigned sum = 0;
  for (size_t i = 7; i < raw.size(); ++i) sum += static_cast<unsigned char>(raw[i]);
  Check(PacketPreview("binary",raw.substr(0, 5)) == "AA 0D 00 01 00", "header");
  Check(raw[5] == char(sum & 255) && raw[6] == char(sum >> 8), "sum16");
  Check(PacketPreview("binary", raw.substr(7, 5)) == "01 01 01 01 00", "buttons");
  Check(PacketPreview("binary",raw.substr(12, 8)) == "18 FC F4 01 E8 03 06 FF", "axes");
}
}  // namespace

int main() {
  Formats();
  StructFormats();
  GamepadRoundTrip();
}
