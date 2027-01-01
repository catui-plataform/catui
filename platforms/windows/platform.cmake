# Windows build settings. The resource file has the icon, the version and the UTF-8 manifest.
foreach(one catui catui_media catui_party)
  string(REPLACE "catui_" "CATui " what "${one}")
  string(REPLACE "catui" "CATui" what "${what}")
  configure_file(platforms/windows/program.rc.in ${one}.rc @ONLY)
  target_sources(${one} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/${one}.rc)
  target_link_options(${one} PRIVATE -static)
endforeach()
target_link_libraries(catui PRIVATE d3d11 dwmapi runtimeobject ole32 oleaut32 uuid)  # window capture (session/seamless_windows.cpp)
target_link_libraries(rcheevos PUBLIC winpthread)  # clock_gettime
target_link_libraries(catui PRIVATE dxgi pdh)  # the graphics card in the stats (core/sensors.cpp)
target_link_libraries(catui PRIVATE wlanapi bthprops iphlpapi)  # core/device_status.cpp
target_link_options(catui PRIVATE LINKER:--stack,8388608)  # same stack size as on Linux, some cores need it
set_target_properties(catui catui_media catui_party PROPERTIES WIN32_EXECUTABLE ON)  # don't open a console
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/seamless_fixture_windows.cpp)
  add_executable(seamless_fixture EXCLUDE_FROM_ALL tests/seamless_fixture_windows.cpp)  # simulated PC game, for the tests
  target_link_libraries(seamless_fixture PRIVATE d3d11)
  target_link_options(seamless_fixture PRIVATE -static)
endif()
