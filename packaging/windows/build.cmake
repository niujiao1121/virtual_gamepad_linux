# 交叉编译时不要引用宿主机的 SDL 和 ImGui。
set(deps "${CMAKE_BINARY_DIR}/deps")
set(sdl "${deps}/SDL2-2.30.2/x86_64-w64-mingw32")
set(imgui "${deps}/imgui-1.90.9")
set(vigem "${deps}/ViGEmClient-1.16.18.0")
add_executable(virtual-gamepad WIN32
  src/main.cpp src/controller_ui.cpp src/cli.cpp src/virtual_gamepad_windows.cpp
  src/windows_driver.cpp
  ${imgui}/imgui.cpp ${imgui}/imgui_draw.cpp ${imgui}/imgui_tables.cpp
  ${imgui}/imgui_widgets.cpp ${imgui}/backends/imgui_impl_sdl2.cpp
  ${imgui}/backends/imgui_impl_opengl3.cpp)
target_include_directories(virtual-gamepad PRIVATE
  ${sdl}/include/SDL2 ${imgui} ${imgui}/backends ${vigem}/include)
target_compile_definitions(virtual-gamepad PRIVATE NOMINMAX SDL_MAIN_HANDLED
  VIGEM_DYNAMIC VIRTUAL_GAMEPAD_VERSION="${PROJECT_VERSION}")
target_link_options(virtual-gamepad PRIVATE -static -s)
target_link_libraries(virtual-gamepad PRIVATE "${sdl}/lib/libSDL2.dll.a"
  "${deps}/ViGEmClient.dll" opengl32 imm32 dwmapi crypt32 shell32 comctl32)
install(TARGETS virtual-gamepad RUNTIME DESTINATION .)
install(FILES ${sdl}/bin/SDL2.dll ${deps}/ViGEmClient.dll packaging/windows/README.txt DESTINATION .)
install(FILES ${sdl}/../COPYING.txt DESTINATION . RENAME LICENSE-SDL2.txt)
install(FILES ${vigem}/LICENSE DESTINATION . RENAME LICENSE-ViGEmClient.txt)
install(FILES ${imgui}/LICENSE.txt DESTINATION . RENAME LICENSE-ImGui.txt)

# 构建脚本已验证上游 SHA-256，运行时在请求提权前再次核对。
file(SHA256 "${deps}/ViGEmBus.exe" driver_hash)
set_source_files_properties(src/windows_driver.cpp PROPERTIES
  COMPILE_DEFINITIONS "DRIVER_SHA256=\"${driver_hash}\"")
install(FILES ${deps}/ViGEmBus.exe DESTINATION driver)
install(FILES packaging/windows/LICENSE-ViGEmBus.txt DESTINATION .)
