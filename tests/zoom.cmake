# 用正式入口、渲染后端和窗口逻辑构建测试程序。采样代码不进入发布包。
function(add_zoom_test app)
  get_target_property(sources ${app} SOURCES)
  # 仅由本地脚本或显式构建目标启动，不进入默认构建和发布测试。
  add_executable(test_zoom EXCLUDE_FROM_ALL tests/zoom.cpp ${sources})
  target_include_directories(test_zoom PRIVATE tests src "$<TARGET_PROPERTY:${app},INCLUDE_DIRECTORIES>")
  target_compile_definitions(test_zoom PRIVATE VGP_ZOOM_TEST "$<TARGET_PROPERTY:${app},COMPILE_DEFINITIONS>")
  target_link_directories(test_zoom PRIVATE "$<TARGET_PROPERTY:${app},LINK_DIRECTORIES>")
  target_link_libraries(test_zoom PRIVATE "$<TARGET_PROPERTY:${app},LINK_LIBRARIES>")
  if(WIN32)
    target_link_options(test_zoom PRIVATE -static)
    target_link_libraries(test_zoom PRIVATE gdi32)
    add_custom_command(TARGET test_zoom POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${sdl}/bin/SDL2.dll" "$<TARGET_FILE_DIR:test_zoom>")
  endif()
endfunction()
