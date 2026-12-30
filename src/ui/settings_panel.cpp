#include "ui/settings_panel.h"
#include "imgui.h"
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdio>
#include <stdexcept>

namespace fs = std::filesystem;
namespace {
constexpr ImU32 accent = IM_COL32(111,227,194,255);
constexpr ImU32 dim = IM_COL32(151,166,183,255);
constexpr ImU32 red = IM_COL32(255,117,125,255);
// 使用有界编辑缓冲区，文件中很长的合法路径不会被一次绘制截断。
void Edit(const char* label, std::string& value) {
  std::array<char, 4097> buf{};
  std::snprintf(buf.data(), buf.size(), "%s", value.c_str());
  if (ImGui::InputText(label, buf.data(), buf.size())) value = buf.data();
}

void Number(const char* label, double& value) {
  ImGui::InputDouble(label, &value, 0, 0, "%.8g");
}

void Bound(const char* label, std::optional<double>& value) {
  ImGui::PushID(label);
  bool enabled = value.has_value();
  if (ImGui::Checkbox(label, &enabled)) {
    if (enabled) value = 0;
    else value.reset();
  }
  if (value) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(73);
    Number("##limit", *value);
  }
  ImGui::PopID();
}

void Section(const char* title) {
  ImGui::Spacing();
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(accent), "%s", title);
  ImGui::Separator();
}

void Message(const std::string& message) {
  ImGui::TextWrapped("%s", message.c_str());
}
}  // namespace

SettingsPanel::SettingsPanel(fs::path root) : root_(std::move(root)) {
  try {
    if (fs::exists(root_ / "active.toml")) active_ = Profile::Load(root_ / "active.toml");
  } catch (const std::exception& e) {
    startup_error_ = std::string("Using defaults. ") + e.what();
  }
}

void SettingsPanel::RefreshFiles() {
  files_.clear();
  const auto dir = root_ / "profiles";
  if (fs::exists(dir)) {
    for (const auto& entry : fs::directory_iterator(dir))
      if (entry.is_regular_file() && entry.path().extension() == ".toml")
        files_.push_back(entry.path().filename().u8string());
    std::sort(files_.begin(), files_.end());
  }
}

void SettingsPanel::Toggle() {
  open_ = !open_;
  if (!open_) return;
  templates_.clear();
  draft_ = active_;
  source_ = applied_source_;
  filename_ = source_.empty() ? "" : source_.u8string();
  message_ = startup_error_;
  try { RefreshFiles(); } catch (const std::exception& e) { message_ = e.what(); }
}

void SettingsPanel::Submit(const GamepadState& state) {
  if (!open_) preview_ = state;
  if (active_.network_output) sender.Submit(state);
}

void SettingsPanel::Apply() {
  draft_.Validate();
  draft_.Save(root_ / "active.toml");
  sender.Stop();
  active_ = draft_;
  applied_source_ = source_;
  startup_error_.clear();
  message_ = "Applied. Network is in standby.";
}

void SettingsPanel::Load(Profile profile, fs::path source) {
  // 只在新文件完整通过校验后切换草稿并停止旧发送任务。
  sender.Stop();
  templates_.clear();
  draft_ = std::move(profile);
  source_ = std::move(source);
  filename_ = source_.u8string();
  message_ = "Draft loaded. Apply to switch profiles.";
}

fs::path SettingsPanel::FilePath() const {
  if (filename_.empty()) throw std::runtime_error("Enter a file name or full path");
  auto path = fs::u8path(filename_);
  if (path.is_relative()) path = root_ / "profiles" / path;
  if (path.extension().empty()) path += ".toml";
  if (path.extension() != ".toml") throw std::runtime_error("Use a .toml file");
  if (fs::weakly_canonical(path) == fs::weakly_canonical(root_ / "active.toml"))
    throw std::runtime_error("active.toml is reserved for applied settings");
  return path;
}

void SettingsPanel::TransmissionControl() {
  const float width = std::max(124.f, ImGui::CalcTextSize("Apply & Start").x + 16);
  ImGui::SameLine(ImGui::GetWindowWidth() - width - 12);
  const auto stats = sender.Stats();
  if (stats.running || !stats.error.empty()) {
    if (ImGui::Button("Stop", ImVec2(width, 24))) {
      sender.Stop();
      message_ = "Stopped.";
    }
  } else {
    ImGui::BeginDisabled(!draft_.network_output);
    if (ImGui::Button("Apply & Start", ImVec2(width, 24))) {
      try {
        Apply();
        sender.Start(active_);
        Toggle();
      } catch (const std::exception& e) { message_ = e.what(); }
    }
    ImGui::EndDisabled();
  }
}

void SettingsPanel::General() {
  const auto stats = sender.Stats();
  Section("OUTPUTS");
  ImGui::Checkbox("Virtual gamepad", &draft_.virtual_output);
  ImGui::SameLine();
  ImGui::Checkbox("Network output", &draft_.network_output);
  Section("UDP  /  IPv4");
  ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.53f);
  Edit("Target IP", draft_.host);
  ImGui::InputInt("Port", &draft_.port, 0);
  ImGui::InputInt("Frequency (Hz)", &draft_.frequency, 1, 10);
  ImGui::PopItemWidth();
  Section("ACTIVE OUTPUT");
  ImGui::Text("%s   %s:%d   %u Hz", stats.status(), active_.host.c_str(), active_.port, stats.rate);
  if (!stats.error.empty()) Message(stats.error);
  ImGui::TextDisabled("TX %llu    ERR %llu", static_cast<unsigned long long>(stats.sent),
                      static_cast<unsigned long long>(stats.errors));
  ImGui::Spacing();
  ImGui::TextWrapped("Apply or OK saves settings in standby. Apply & Start also begins sending.");
  ImGui::TextDisabled("TX counts local sends only.");
  if (!stats.packet.empty()) {
    Section("LAST PACKET");
    ImGui::Text("%s   %zu bytes", active_.encoding.c_str(), stats.packet.size());
    Message(PacketPreview(active_.encoding, stats.packet));
  }
}

void SettingsPanel::Mapping() {
  Section("ENCODING");
  // 同类格式共用模板，临时切换时保留其他类别的未保存编辑。
  auto group = [](const std::string& type) {
    if (type == "struct") return "struct";
    return UsesBinaryLayout(type) ? "binary" : type == "ascii" ? "ascii" : "fields";
  };
  ImGui::SetNextItemWidth(150);
  if (ImGui::BeginCombo("Format", draft_.encoding.c_str())) {
    for (auto type : kEncodings) {
      if (!ImGui::Selectable(type, draft_.encoding == type)) continue;
      templates_[group(draft_.encoding)] = draft_.pattern;
      draft_.encoding = type;
      auto saved = templates_.find(group(type));
      draft_.pattern = saved == templates_.end() ? "" : saved->second;
      if (saved == templates_.end() && (UsesBinaryLayout(type) || draft_.encoding == "ascii")) {
        try {
          MappingEngine engine(draft_);
          const auto& fields = engine.Update({});
          for (const auto& field : fields) {
            const auto& name = field.first;
            if (draft_.encoding == "struct") {
              if (!draft_.pattern.empty()) draft_.pattern += ", ";
              draft_.pattern += "'" + name + "'";
            } else {
              if (!draft_.pattern.empty()) draft_.pattern += " ";
              draft_.pattern += UsesBinaryLayout(type) ? "f32:" + name : "{" + name + "}";
            }
          }
          if (draft_.encoding == "struct") {
            draft_.pattern = "endian = 'little'\n[payload]\nformat = '" +
                             std::to_string(fields.size()) + "f'\nvalues = [" + draft_.pattern + "]";
          }
          if (draft_.pattern.size() > 4096) draft_.pattern.clear();
        } catch (const std::exception&) { /* 下方预览显示映射错误。 */ }
      }
    }
    ImGui::EndCombo();
  }
  std::array<char, 4097> pattern{};
  std::snprintf(pattern.data(), pattern.size(), "%s", draft_.pattern.c_str());
  const bool is_struct = draft_.encoding == "struct";
  if (ImGui::InputTextMultiline(is_struct ? "##struct" : "##template", pattern.data(), pattern.size(),
                                {-1, ImGui::GetTextLineHeight() * (is_struct ? 10 : 3) + 8}))
    draft_.pattern = pattern.data();
  if (draft_.encoding == "ascii")
    ImGui::TextDisabled("{name}    {name:.3f}    {name:+.2f}    {name:d}");
  else if (is_struct)
    ImGui::TextWrapped("TOML inside [encoding]: [header] [payload] [footer]  |  b B h H i I l L f d x  |  sequence, length(payload), sum16(payload)");
  else if (UsesBinaryLayout(draft_.encoding))
    ImGui::TextWrapped("le / be   u8 i8 u16 i16 u32 i32 f32 f64   |   u8:0xAA u16:@seq i16:lx sum16:0:5");
  else
    ImGui::TextWrapped("Field names separated by spaces. Leave empty for all fields in alphabetical order.");
  if (ImGui::TreeNode("Test input (preview only)")) {
    ImGui::PushItemWidth(132);
    ImGui::SliderFloat("LX", &preview_.lx, -1, 1);
    ImGui::SameLine();
    ImGui::SliderFloat("LY", &preview_.ly, -1, 1);
    ImGui::SliderFloat("RX", &preview_.rx, -1, 1);
    ImGui::SameLine();
    ImGui::SliderFloat("RY", &preview_.ry, -1, 1);
    ImGui::SliderFloat("LT", &preview_.lt, 0, 1);
    ImGui::SameLine();
    ImGui::SliderFloat("RT", &preview_.rt, 0, 1);
    ImGui::PopItemWidth();
    if (ImGui::SmallButton("Neutral")) preview_ = {};
    ImGui::TreePop();
  }
  try {
    draft_.Validate();
    MappingEngine engine(draft_);
    const auto& values = engine.Update(preview_);
    const auto sample = PacketEncoder(draft_, values).Encode(values);
    ImGui::TextWrapped("Preview (%zu bytes): %s", sample.size(),
                       PacketPreview(draft_.encoding, sample).c_str());
  } catch (const std::exception& e) {
    ImGui::TextWrapped("Check draft: %s", e.what());
  }
  Section("VARIABLES  /  initial values");
  for (size_t i = 0; i < draft_.variables.size(); ++i) {
    auto& v = draft_.variables[i];
    ImGui::PushID(static_cast<int>(i));
    ImGui::SetNextItemWidth(130);
    Edit("##name", v.first);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100);
    Number("##initial", v.second);
    ImGui::SameLine();
    bool remove = ImGui::SmallButton("Remove");
    ImGui::PopID();
    if (remove) { draft_.variables.erase(draft_.variables.begin() + i); break; }
  }
  if (ImGui::Button("+ Variable")) draft_.variables.emplace_back("", 0);
  Section("INPUT MAPPING");
  ImGui::TextWrapped("LX LY RX RY LT RT  |  A B X Y LB RB LS RS BACK GUIDE START DPAD_UP/DOWN/LEFT/RIGHT  |  combos: LB+RB");
  ImGui::TextDisabled("Input              Target             Action");
  ImGui::PushID("bindings");
  for (size_t i = 0; i < draft_.bindings.size(); ++i) {
    auto& b = draft_.bindings[i];
    ImGui::PushID(static_cast<int>(i));
    ImGui::SetNextItemWidth(118);
    Edit("##source", b.source);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(116);
    Edit("##target", b.target);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(104);
    if (ImGui::BeginCombo("##action", b.action.c_str())) {
      for (const char* action : {"axis","set","increment","toggle","hold"})
        if (ImGui::Selectable(action, b.action == action)) b.action = action;
      ImGui::EndCombo();
    }
    ImGui::SetNextItemWidth(73);
    if (b.action == "axis") {
      Number("Scale", b.scale);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(73);
      Number("Deadzone", b.deadzone);
    } else Number("Value", b.value);
    ImGui::SameLine();
    bool remove = ImGui::SmallButton("Remove");
    Bound("Min", b.minimum);
    ImGui::SameLine();
    Bound("Max", b.maximum);
    ImGui::Separator();
    ImGui::PopID();
    if (remove) { draft_.bindings.erase(draft_.bindings.begin() + i); break; }
  }
  ImGui::PopID();
  if (ImGui::Button("+ Mapping")) draft_.bindings.emplace_back();
}

void SettingsPanel::Profiles() {
  Section("PROFILE");
  ImGui::SetNextItemWidth(-100);
  Edit("Name", draft_.name);
  if (ImGui::Button("New")) {
    // 新建方案时保留用户选择的输出开关。
    auto p = Profile::New();
    p.virtual_output = draft_.virtual_output;
    p.network_output = draft_.network_output;
    Load(std::move(p), {});
  }
  ImGui::SameLine();
  if (ImGui::Button("Refresh")) RefreshFiles();
  Section("FILES");
  Message((root_ / "profiles").u8string());
  if (ImGui::BeginCombo("Saved profiles", "Select file...")) {
    for (const auto& name : files_)
      if (ImGui::Selectable(name.c_str())) filename_ = name;
    ImGui::EndCombo();
  }
  ImGui::SetNextItemWidth(-1);
  Edit("##filename", filename_);
  ImGui::TextWrapped("Enter a name in this folder or paste a full .toml path. Loading stops transmission.");
  if (ImGui::Button("Load")) {
    auto path = FilePath();
    Load(Profile::Load(path), path);
  }
  ImGui::SameLine();
  if (ImGui::Button("Save")) {
    auto path = FilePath();
    if (fs::exists(path) && (source_.empty() || !fs::equivalent(source_, path)))
      throw std::runtime_error("Load this file first or choose a new name");
    draft_.Save(path);
    source_ = path;
    RefreshFiles();
    message_ = "Profile saved.";
  }
  ImGui::SameLine();
  if (ImGui::Button("Save as...")) {
    auto path = FilePath();
    if (fs::exists(path)) throw std::runtime_error("Choose a new file name above");
    draft_.Save(path);
    source_ = path;
    RefreshFiles();
    message_ = "Saved a new profile.";
  }
}

void SettingsPanel::Draw() {
  // 独立的模态编辑层。小窗口中仅滚动内容，始终保留取消和应用操作。
  const auto size = ImGui::GetIO().DisplaySize;
  ImGui::GetWindowDrawList()->AddRectFilled({0,0},size,IM_COL32(4,8,12,184));
  ImGui::SetNextWindowPos({size.x/2,size.y/2}, ImGuiCond_Always, {0.5f,0.5f});
  ImGui::SetNextWindowSize({std::min(690.f,size.x-12), std::min(500.f,size.y-12)});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12,10});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 10);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(22,27,34,255));
  ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(38,48,59,255));
  ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(35,82,81,255));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(41,113,105,255));
  ImGui::PushStyleColor(ImGuiCol_CheckMark, accent);
  ImGui::PushStyleColor(ImGuiCol_Tab, IM_COL32(32,46,55,255));
  ImGui::PushStyleColor(ImGuiCol_TabHovered, IM_COL32(42,106,98,255));
  ImGui::PushStyleColor(ImGuiCol_TabActive, IM_COL32(35,82,81,255));
  ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(35,82,81,255));
  ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
               ImGuiWindowFlags_NoSavedSettings);
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(accent), "SETTINGS   /   F8");
  // 标题居中，左右保留对称空间，长方案名通过悬停查看。
  const float width = ImGui::GetWindowWidth();
  const float name_width = width - 2*(ImGui::GetCursorPosX() + ImGui::CalcTextSize("SETTINGS   /   F8").x + 8);
  std::string title = draft_.name;
  if (ImGui::CalcTextSize(title.c_str()).x > name_width) {
    const char* end = nullptr;
    ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), name_width - ImGui::CalcTextSize("...").x,
                                   0, title.c_str(), nullptr, &end);
    title.resize(static_cast<size_t>(end - title.c_str()));
    title += "...";
  }
  ImGui::SameLine(std::round((width - ImGui::CalcTextSize(title.c_str()).x)/2));
  ImGui::TextDisabled("%s", title.c_str());
  if (title != draft_.name && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", draft_.name.c_str());
  const auto stats = sender.Stats();
  ImGui::SameLine(width - 12 - ImGui::CalcTextSize(stats.status()).x);
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(!stats.error.empty() ? red :
                     stats.running ? accent : dim), "%s", stats.status());
  if (ImGui::BeginTabBar("pages")) {
    for (const char* tab : {"General","Mapping","Profiles"}) {
      if (!ImGui::BeginTabItem(tab)) continue;
      ImGui::BeginChild(tab, {0,-(37 + ImGui::GetTextLineHeight())});
      try {
        if (*tab == 'G') General();
        if (*tab == 'M') Mapping();
        if (*tab == 'P') Profiles();
      } catch (const std::exception& e) { message_ = e.what(); }
      ImGui::EndChild();
      ImGui::EndTabItem();
    }
    // 固定帮助入口，只打开项目文档，不读取方案中提供的网址。
    if (ImGui::TabItemButton("Profile syntax", ImGuiTabItemFlags_Trailing)) {
      if (SDL_OpenURL(kProfileSyntaxUrl) != 0)
        message_ = std::string("Open in browser: ") + kProfileSyntaxUrl;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open on GitHub\n%s", kProfileSyntaxUrl);
    ImGui::EndTabBar();
  }
  ImGui::Separator();
  ImGui::TextUnformatted(message_.empty() ? "Esc   Close without applying" : message_.c_str());
  if (ImGui::IsItemHovered() && !message_.empty()) ImGui::SetTooltip("%s", message_.c_str());
  if (ImGui::Button("Cancel", {84,24})) Toggle();
  ImGui::SameLine();
  const bool apply = ImGui::Button("Apply", {84,24});
  ImGui::SameLine();
  const bool ok = ImGui::Button("OK", {84,24});
  TransmissionControl();
  if (apply || ok) {
    try { Apply(); if (ok) Toggle(); }
    catch (const std::exception& e) { message_ = e.what(); }
  }
  ImGui::End();
  ImGui::PopStyleColor(9);
  ImGui::PopStyleVar(3);
}
