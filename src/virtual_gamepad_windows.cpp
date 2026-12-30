#include <windows.h>
#include <ViGEmClient.h>
#include "virtual_gamepad.h"
#include "x360_report.h"

VirtualGamepadDevice::VirtualGamepadDevice() = default;
VirtualGamepadDevice::~VirtualGamepadDevice() { Destroy(); }
bool VirtualGamepadDevice::ready() const { return attached_; }
const std::string& VirtualGamepadDevice::error() const { return error_; }
const std::string& VirtualGamepadDevice::device_path() const { return path_; }

bool VirtualGamepadDevice::Fail(unsigned code, const char* message) {
  Destroy();
  code_ = code;
  error_ = message;
  return false;
}

bool VirtualGamepadDevice::Create() {
  Destroy();
  code_ = 0;
  error_.clear();
  client_ = vigem_alloc();
  if (!client_) return Fail(ERROR_OUTOFMEMORY, "Client allocation failed");
  auto result = vigem_connect(client_);
  if (!VIGEM_SUCCESS(result))
    return Fail(result, "Cannot connect to ViGEmBus. Check the driver and click Reconnect.");
  connected_ = true;
  target_ = vigem_target_x360_alloc();
  if (!target_) return Fail(ERROR_OUTOFMEMORY, "Target allocation failed");
  result = vigem_target_add(client_, target_);
  if (!VIGEM_SUCCESS(result))
    return Fail(result, "Cannot attach Xbox 360 controller.");
  attached_ = true;
  return true;
}

void VirtualGamepadDevice::Destroy() {
  // 重连、关闭和部分初始化失败共用清理路径。
  if (attached_) {
    vigem_target_x360_update(client_, target_, XUSB_REPORT{});
    vigem_target_remove(client_, target_);
  }
  if (target_) vigem_target_free(target_);
  if (connected_) vigem_disconnect(client_);
  if (client_) vigem_free(client_);
  client_ = nullptr;
  target_ = nullptr;
  connected_ = attached_ = false;
}

bool VirtualGamepadDevice::SendState(const GamepadState& state) {
  if (!ready()) return false;
  const auto result = vigem_target_x360_update(client_, target_, MakeReport<XUSB_REPORT>(state));
  if (!VIGEM_SUCCESS(result))
    return Fail(result, "Controller update failed. Click Reconnect.");
  return true;
}
