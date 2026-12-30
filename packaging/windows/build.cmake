# 交叉编译时不要引用宿主机的 SDL 和 ImGui。
set(deps "${CMAKE_BINARY_DIR}/deps")
set(sdl "${deps}/SDL2-2.30.2/x86_64-w64-mingw32")
set(imgui "${deps}/imgui-1.90.9")
add_executable(virtual-gamepad WIN32
  ${app_sources}
  src/gamepad/virtual_gamepad_windows.cpp
  src/gamepad/windows_driver.cpp
  ${imgui}/imgui.cpp ${imgui}/imgui_draw.cpp ${imgui}/imgui_tables.cpp
  ${imgui}/imgui_widgets.cpp ${imgui}/backends/imgui_impl_sdl2.cpp
  ${imgui}/backends/imgui_impl_sdlrenderer2.cpp)
target_include_directories(virtual-gamepad PRIVATE
  ${sdl}/include/SDL2 ${imgui} ${imgui}/backends)
target_compile_definitions(virtual-gamepad PRIVATE NOMINMAX SDL_MAIN_HANDLED
  VIRTUAL_GAMEPAD_VERSION="${PROJECT_VERSION}")
target_link_options(virtual-gamepad PRIVATE -static -s)
target_link_libraries(virtual-gamepad PRIVATE gamepad_network "${sdl}/lib/libSDL2.dll.a"
  setupapi imm32 dwmapi crypt32 shell32 comctl32)
install(TARGETS virtual-gamepad RUNTIME DESTINATION .)
install(FILES ${sdl}/bin/SDL2.dll DESTINATION .)

# 随包保留各依赖的完整声明，统一生成一份文档。
set(notices "${CMAKE_BINARY_DIR}/THIRD_PARTY_NOTICES.txt")
file(WRITE "${notices}" "Third-party notices\n")
function(append_notice component path)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
  file(READ "${path}" license_text)
  file(APPEND "${notices}" "\n===== ${component} =====\n\n${license_text}\n")
endfunction()
append_notice("SDL2" "${sdl}/../COPYING.txt")
append_notice("Dear ImGui" "${imgui}/LICENSE.txt")
append_notice("VIIPER v0.10.3, Copyright (C) 2025-2026 Peter Repukat, GPL-3.0-or-later (https://github.com/Alia5/VIIPER)" "${deps}/VIIPER-0.10.3/LICENSE.txt")
append_notice("usbip-win2" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/LICENSE-usbip-win2.txt")
append_notice("toml++" "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tomlplusplus/LICENSE.txt")
install(FILES "${notices}" DESTINATION .)

# 将独立服务和对应源码一起分发。
install(PROGRAMS ${deps}/viiper-0.10.3.exe DESTINATION . RENAME viiper.exe)
install(FILES ${deps}/VIIPER-0.10.3.tar.gz DESTINATION .)

# 构建脚本已验证上游 SHA-256，运行时在请求提权前再次核对。
file(SHA256 "${deps}/USBip-0.9.8.1-x64.exe" driver_hash)
set_source_files_properties(src/gamepad/windows_driver.cpp PROPERTIES
  COMPILE_DEFINITIONS "DRIVER_SHA256=\"${driver_hash}\"")
install(FILES ${deps}/USBip-0.9.8.1-x64.exe DESTINATION driver)

if(BUILD_TESTING)
  add_zoom_test(virtual-gamepad)
  add_executable(test_windows_resize tests/windows_resize.cpp)
  target_include_directories(test_windows_resize PRIVATE src ${sdl}/include/SDL2)
  target_compile_definitions(test_windows_resize PRIVATE NOMINMAX SDL_MAIN_HANDLED)
  target_link_options(test_windows_resize PRIVATE -static)
  target_link_libraries(test_windows_resize PRIVATE "${sdl}/lib/libSDL2.dll.a" comctl32)
  add_test(NAME windows_resize COMMAND test_windows_resize)
  set_tests_properties(windows_resize PROPERTIES ENVIRONMENT "PATH=${sdl}/bin")
endif()
