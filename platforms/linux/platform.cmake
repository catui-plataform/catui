# Seamless: XWayland capture (session/seamless_linux.cpp) and the guard library (session/guard)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SEAMLESS REQUIRED IMPORTED_TARGET x11 x11-xcb xext xcomposite xdamage xcb xcb-dri3)
target_link_libraries(catui PRIVATE PkgConfig::SEAMLESS)
pkg_check_modules(GUARD REQUIRED IMPORTED_TARGET x11 xi xcursor xcomposite xcb xcb-composite)
add_library(catui_guard SHARED src/session/guard/linux.cpp)
target_include_directories(catui_guard PRIVATE src third_party)  # third_party: SDL function tables (session/guard/sdl_pads.hpp)
target_link_libraries(catui_guard PRIVATE PkgConfig::GUARD dl)
target_compile_options(catui_guard PRIVATE -Wall -Wextra)  # keep the default visibility, the hooks have to be exported
set_target_properties(catui_guard PROPERTIES PREFIX "lib" OUTPUT_NAME "catui_guard")
add_dependencies(catui catui_guard)  # loaded at runtime by Seamless
if(EXISTS ${CMAKE_SOURCE_DIR}/tests)
  add_executable(seamless_fixture EXCLUDE_FROM_ALL tests/seamless_fixture.c)  # simulated PC game, for the tests
  target_link_libraries(seamless_fixture PRIVATE PkgConfig::SEAMLESS)
  add_executable(pads_fixture EXCLUDE_FROM_ALL tests/pads_fixture.c)  # simulated emulator, for the controller tests
  target_link_libraries(pads_fixture PRIVATE SDL3::SDL3)
endif()
# Functions of session/core_gl.cpp that cores have to find before the ones in libGL.
foreach(name glXGetProcAddress glXGetProcAddressARB glXQueryVersion glXGetClientString)
  target_link_options(catui PRIVATE LINKER:--export-dynamic-symbol=${name})
endforeach()
