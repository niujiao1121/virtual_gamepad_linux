cmake_minimum_required(VERSION 3.16)
project(virtual_gamepad_linux VERSION 0.5.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)
include(tests/zoom.cmake)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
add_library(gamepad_network STATIC
  src/network/profile.cpp
  src/network/encoding.cpp
  src/network/mapping.cpp
  src/network/udp_sender.cpp
)
target_include_directories(gamepad_network PUBLIC src PRIVATE third_party/tomlplusplus)
target_link_libraries(gamepad_network PUBLIC Threads::Threads)
target_compile_options(gamepad_network PRIVATE -Wall -Wextra -Wpedantic)

# 两个平台共用同一组入口和面板源文件，面板测试复用界面部分。
set(panel_sources
  src/ui/controller_ui.cpp
  src/ui/settings_panel.cpp
)
set(app_sources
  src/main.cpp
  src/app/cli.cpp
  ${panel_sources}
)

if(WIN32)
  target_link_libraries(gamepad_network PUBLIC ws2_32)
  include(packaging/windows/build.cmake)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)
pkg_check_modules(X11 QUIET IMPORTED_TARGET x11)
add_library(panel_platform INTERFACE)
if(X11_FOUND)
  target_compile_definitions(panel_platform INTERFACE VGP_HAVE_X11)
  target_link_libraries(panel_platform INTERFACE PkgConfig::X11)
  pkg_check_modules(XEXT QUIET IMPORTED_TARGET xext)
  if(XEXT_FOUND)
    target_compile_definitions(panel_platform INTERFACE VGP_HAVE_XSYNC)
    target_link_libraries(panel_platform INTERFACE PkgConfig::XEXT)
  endif()
endif()
pkg_check_modules(IMGUI REQUIRED imgui)
find_package(OpenGL REQUIRED)

set(IMGUI_BACKEND_DIR "/usr/share/doc/libimgui-dev/examples/backends")
if(NOT EXISTS "${IMGUI_BACKEND_DIR}/imgui_impl_sdl2.cpp")
  message(FATAL_ERROR "找不到 Dear ImGui backend 源码，请确认已安装 libimgui-dev")
endif()

add_executable(virtual_gamepad_linux
  ${app_sources}
  src/zoom/x11_zoom.cpp
  src/gamepad/virtual_gamepad.cpp
  "${IMGUI_BACKEND_DIR}/imgui_impl_sdl2.cpp"
  "${IMGUI_BACKEND_DIR}/imgui_impl_opengl3.cpp"
)

set_target_properties(virtual_gamepad_linux PROPERTIES
  OUTPUT_NAME virtual-gamepad
)

target_include_directories(virtual_gamepad_linux PRIVATE
  src
  ${SDL2_INCLUDE_DIRS}
  ${IMGUI_INCLUDE_DIRS}
  /usr/include/imgui
  /usr/include/imgui/backends
)

target_compile_definitions(virtual_gamepad_linux PRIVATE
  ${SDL2_CFLAGS_OTHER}
  ${IMGUI_CFLAGS_OTHER}
  IMGUI_IMPL_OPENGL_LOADER_GLAD
  VIRTUAL_GAMEPAD_VERSION="${PROJECT_VERSION}"
)

target_link_directories(virtual_gamepad_linux PRIVATE
  ${SDL2_LIBRARY_DIRS}
  ${IMGUI_LIBRARY_DIRS}
)

target_link_libraries(virtual_gamepad_linux PRIVATE
  gamepad_network panel_platform
  ${SDL2_LIBRARIES}
  ${IMGUI_LIBRARIES}
  OpenGL::GL
  dl
)

target_compile_options(virtual_gamepad_linux PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

if(BUILD_TESTING)
  if(X11_FOUND)
    add_zoom_test(virtual_gamepad_linux)
  endif()
  add_executable(test_panel tests/panel.cpp ${panel_sources} src/gamepad/virtual_gamepad.cpp)
  target_include_directories(test_panel PRIVATE ${SDL2_INCLUDE_DIRS} ${IMGUI_INCLUDE_DIRS})
  target_link_directories(test_panel PRIVATE ${SDL2_LIBRARY_DIRS} ${IMGUI_LIBRARY_DIRS})
  target_link_libraries(test_panel PRIVATE gamepad_network panel_platform ${SDL2_LIBRARIES} ${IMGUI_LIBRARIES})
  add_test(NAME panel_loopback COMMAND test_panel)
  add_executable(test_encoding tests/encoding.cpp)
  target_link_libraries(test_encoding PRIVATE gamepad_network)
  add_test(NAME encoding COMMAND test_encoding)
  add_executable(test_network tests/network.cpp)
  target_link_libraries(test_network PRIVATE gamepad_network)
  add_test(NAME profiles_and_mapping COMMAND test_network)
  add_test(NAME udp_loopback COMMAND test_network loopback)
  add_executable(test_zoom_log tests/zoom_log.cpp)
  target_include_directories(test_zoom_log PRIVATE src)
  add_test(NAME zoom_log COMMAND test_zoom_log)

  add_executable(test_zoom_anchor tests/zoom_anchor.cpp)
  target_include_directories(test_zoom_anchor PRIVATE src)
  add_test(NAME zoom_anchor COMMAND test_zoom_anchor)
  add_executable(test_x360_report tests/x360_report.cpp)
  target_include_directories(test_x360_report PRIVATE src)
  add_test(NAME x360_report COMMAND test_x360_report)

  add_test(
    NAME cli_version
    COMMAND $<TARGET_FILE:virtual_gamepad_linux> --version
  )
  set_tests_properties(cli_version PROPERTIES
    PASS_REGULAR_EXPRESSION "virtual-gamepad ${PROJECT_VERSION}"
  )

  add_test(
    NAME cli_help
    COMMAND $<TARGET_FILE:virtual_gamepad_linux> --help
  )
  set_tests_properties(cli_help PROPERTIES
    PASS_REGULAR_EXPRESSION "Virtual Gamepad for Linux ${PROJECT_VERSION}"
  )

  add_test(
    NAME cli_rejects_unknown_option
    COMMAND $<TARGET_FILE:virtual_gamepad_linux> --unknown-option
  )
  set_tests_properties(cli_rejects_unknown_option PROPERTIES
    WILL_FAIL TRUE
  )
endif()

install(FILES third_party/tomlplusplus/LICENSE.txt DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/virtual-gamepad-linux" RENAME LICENSE-tomlplusplus.txt)
install(TARGETS virtual_gamepad_linux
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

install(FILES completions/virtual-gamepad.bash
  DESTINATION "${CMAKE_INSTALL_DATADIR}/bash-completion/completions"
  RENAME virtual-gamepad
)

install(FILES completions/_virtual-gamepad
  DESTINATION "${CMAKE_INSTALL_DATADIR}/zsh/site-functions"
)

install(FILES completions/virtual-gamepad.fish
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fish/vendor_completions.d"
)

# 系统集成文件随 deb 安装，不再要求用户手工配置 /dev/uinput。
install(FILES packaging/99-virtual-gamepad-uinput.rules
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/udev/rules.d"
)

install(FILES packaging/virtual-gamepad.conf
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/modules-load.d"
)

set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "virtual-gamepad-linux")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Linux virtual Xbox-style gamepad control panel")
set(CPACK_PACKAGE_CONTACT "virtual-gamepad-linux maintainers")
set(CPACK_PACKAGE_HOMEPAGE_URL
    "https://github.com/niujiao1121/virtual_gamepad_linux")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "udev, kmod")
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/postinst")
include(CPack)
