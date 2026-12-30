cmake_minimum_required(VERSION 3.16)
project(virtual_gamepad_linux VERSION 0.4.2 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32)
  include(packaging/windows/build.cmake)
  return()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)
pkg_check_modules(IMGUI REQUIRED imgui)
find_package(OpenGL REQUIRED)

set(IMGUI_BACKEND_DIR "/usr/share/doc/libimgui-dev/examples/backends")
if(NOT EXISTS "${IMGUI_BACKEND_DIR}/imgui_impl_sdl2.cpp")
  message(FATAL_ERROR "找不到 Dear ImGui backend 源码，请确认已安装 libimgui-dev")
endif()

add_executable(virtual_gamepad_linux
  src/main.cpp
  src/cli.cpp
  src/controller_ui.cpp
  src/virtual_gamepad.cpp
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
