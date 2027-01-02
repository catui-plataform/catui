cmake_minimum_required(VERSION 3.20)
project(CATui VERSION 1.4.0 LANGUAGES C CXX)

if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)  # no warning for the downloads below
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# SDL_VERSION, CURL_VERSION and their hashes, shared by all platforms
file(STRINGS platforms/versions.sh versions REGEX "^[A-Z0-9_]+=")
foreach(line ${versions})
  string(REGEX MATCH "^([^=]+)=(.*)$" line "${line}")
  set(${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
endforeach()

option(CATUI_PORTABLE "build SDL and curl into the programs, to run on other Linux distributions" OFF)

# Use the system's SDL if it's recent enough, otherwise download and build it. Many distributions still ship an older version.
if(NOT CATUI_PORTABLE)
  find_package(SDL3 3.4 CONFIG QUIET)
endif()
if(NOT SDL3_FOUND)
  message(STATUS "SDL is downloaded and built with CATui")
  include(FetchContent)
  set(SDL_TEST_LIBRARY OFF)
  # Link statically, so the packages don't need it.
  set(SDL_SHARED OFF)
  set(SDL_STATIC ON)
  FetchContent_Declare(SDL3 URL https://github.com/libsdl-org/SDL/releases/download/release-${SDL_VERSION}/SDL3-${SDL_VERSION}.tar.gz
    URL_HASH SHA256=${SDL_SHA256})
  FetchContent_MakeAvailable(SDL3)
endif()
if(WIN32 OR CATUI_PORTABLE)
  include(platforms/curl.cmake)
else()
  find_package(CURL 8.11 REQUIRED)  # first version with stable WebSocket support. Only used by catui_media and catui_party
endif()

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
list(FILTER SOURCES EXCLUDE REGEX "/src/session/guard/")  # preloaded into the games, see catui_guard
list(FILTER SOURCES EXCLUDE REGEX "/src/library/media.cpp$")  # catui_media
list(FILTER SOURCES EXCLUDE REGEX "/src/core/(party|account|saves|achievements)_net.cpp$")  # catui_party
if(NOT ANDROID)  # only used when CATui is the home screen of the device (core/launcher)
  list(FILTER SOURCES EXCLUDE REGEX "/src/(ui/(apps|app_edit|app_tile)|library/app_art).cpp$")
endif()
if(ANDROID)  # a library loaded by SDL's activity, plus an executable for the child processes
  add_library(catui SHARED ${SOURCES})
  set_target_properties(catui PROPERTIES OUTPUT_NAME main)
  add_executable(catui_program platforms/android/program.cpp)
  target_link_libraries(catui_program PRIVATE catui)
else()
  add_executable(catui ${SOURCES})
endif()
target_include_directories(catui PRIVATE src)
# Optimize for size, these are simple screens where the drawing is done by the canvas.
set_source_files_properties(src/ui/settings.cpp src/ui/account_page.cpp src/ui/welcome.cpp src/ui/player_page.cpp src/ui/debug.cpp src/ui/pretend.cpp src/ui/page_share.cpp src/ui/friend_page.cpp src/api/api.cpp src/core/account.cpp src/core/party_link.cpp src/core/shared_page.cpp src/core/tune.cpp src/audio/chip.cpp src/audio/mixer.cpp src/session/netplay.cpp src/session/core_gl.cpp src/library/library.cpp PROPERTIES COMPILE_OPTIONS -Os)
target_include_directories(catui SYSTEM PRIVATE third_party/stb third_party/dr_libs third_party/gl third_party/libretro third_party/vulkan)
target_compile_definitions(catui PRIVATE CATUI_SOURCE_DIR="${CMAKE_SOURCE_DIR}" CATUI_VERSION="${PROJECT_VERSION}")
target_link_libraries(catui PRIVATE SDL3::SDL3 ${CMAKE_DL_LIBS})  # dl: loads NVML (core/sensors)

# RetroAchievements (library/achievements, session/libretro).
file(GLOB_RECURSE RCHEEVOS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/third_party/rcheevos/src/*.c)
add_library(rcheevos STATIC ${RCHEEVOS})
target_include_directories(rcheevos SYSTEM PUBLIC third_party/rcheevos/include third_party/rcheevos/src third_party/libretro)
target_compile_definitions(rcheevos PUBLIC RC_STATIC RC_DISABLE_LUA RC_HASH_NO_ENCRYPTED)
set_target_properties(rcheevos PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
  target_compile_options(rcheevos PRIVATE -w -ffunction-sections -fdata-sections)
endif()
target_link_libraries(catui PRIVATE rcheevos)

# Disc images in the CHD format (library/disc).
set(CHDR ${CMAKE_SOURCE_DIR}/third_party/libchdr)
file(GLOB CHDR_SOURCES CONFIGURE_DEPENDS ${CHDR}/src/*.c)
add_library(chdr STATIC ${CHDR_SOURCES} ${CHDR}/deps/lzma-25.01/src/LzmaDec.c ${CHDR}/deps/miniz-3.1.1/miniz.c ${CHDR}/deps/zstd-1.5.7/zstddeclib.c)
target_include_directories(chdr SYSTEM PUBLIC ${CHDR}/include)
target_compile_definitions(chdr PRIVATE WANT_RAW_DATA_SECTOR=1 WANT_SUBCODE=0 VERIFY_BLOCK_CRC=1 MINIZ_NO_ARCHIVE_APIS MINIZ_NO_DEFLATE_APIS MINIZ_NO_STDIO MINIZ_NO_TIME)
set_target_properties(chdr PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
if(NOT MSVC)
  target_compile_options(chdr PRIVATE -w -ffunction-sections -fdata-sections)
endif()
target_link_libraries(catui PRIVATE chdr)

# Downloads game media (library/media).
add_executable(catui_media src/library/media.cpp src/library/webp.c src/core/json.cpp src/core/platform.cpp src/core/worker.cpp src/gfx/canvas.cpp src/gfx/stb.cpp)
target_include_directories(catui_media PRIVATE src)
target_include_directories(catui_media SYSTEM PRIVATE third_party/stb third_party/simplewebp)
target_compile_definitions(catui_media PRIVATE CATUI_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(catui_media PRIVATE SDL3::SDL3 CURL::libcurl)
add_dependencies(catui catui_media)

# Network connection for parties, accounts and achievements (core/party_link).
add_executable(catui_party src/core/party_net.cpp src/core/account_net.cpp src/core/saves_net.cpp src/core/achievements_net.cpp src/core/json.cpp)
target_include_directories(catui_party PRIVATE src)
target_link_libraries(catui_party PRIVATE CURL::libcurl)
if(WIN32)
  target_link_libraries(catui_party PRIVATE ws2_32)
endif()
add_dependencies(catui catui_party)
if(CATUI_PORTABLE)
  target_compile_definitions(catui PRIVATE CATUI_PORTABLE)
  target_compile_definitions(catui_media PRIVATE CATUI_PORTABLE)
  target_compile_definitions(catui_party PRIVATE CATUI_PORTABLE)
endif()

if(ANDROID OR WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")  # platforms/<name>/platform.cmake
  string(TOLOWER "${CMAKE_SYSTEM_NAME}" platform)
  include(platforms/${platform}/platform.cmake)
endif()
if(MSVC)
  target_compile_options(catui PRIVATE /W3 /utf-8)
else()
  target_compile_options(catui PRIVATE -Wall -Wextra -Wno-missing-field-initializers -ffunction-sections -fdata-sections)
  # Optimize for size, these are simple screens where the drawing is done by the canvas.
  foreach(screen welcome profile_edit avatar_picker cover_picker words tune_edit friends_playing friend_picker)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/src/ui/${screen}.cpp PROPERTIES COMPILE_OPTIONS -Os)
  endforeach()
  # Drop unused functions and symbol names, which are 10% of the binary.
  # Use CATUI_SYMBOLS=ON to debug crashes.
  option(CATUI_SYMBOLS "keep the names of the functions in the program" OFF)
  target_link_options(catui PRIVATE LINKER:--gc-sections $<$<NOT:$<BOOL:${CATUI_SYMBOLS}>>:LINKER:-s>)
  set_source_files_properties(src/gfx/stb.cpp src/audio/decoders.cpp src/library/webp.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

if(EXISTS ${CMAKE_SOURCE_DIR}/tests)
  add_library(test_core MODULE EXCLUDE_FROM_ALL tests/test_core.c)
  target_include_directories(test_core SYSTEM PRIVATE third_party/libretro)
  set_target_properties(test_core PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
  add_executable(netplay_sim EXCLUDE_FROM_ALL tests/netplay_sim.cpp src/session/netplay.cpp src/core/json.cpp src/core/platform.cpp src/core/worker.cpp src/gfx/stb.cpp)
  target_include_directories(netplay_sim PRIVATE src)
  target_include_directories(netplay_sim SYSTEM PRIVATE third_party/stb)
  target_compile_definitions(netplay_sim PRIVATE CATUI_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_link_libraries(netplay_sim PRIVATE SDL3::SDL3)
  add_executable(live_sim EXCLUDE_FROM_ALL tests/live_sim.cpp src/gfx/live.cpp src/core/json.cpp src/core/platform.cpp src/core/worker.cpp src/gfx/canvas.cpp src/gfx/stb.cpp)
  target_include_directories(live_sim PRIVATE src)
  target_include_directories(live_sim SYSTEM PRIVATE third_party/stb)
  target_compile_definitions(live_sim PRIVATE CATUI_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_link_libraries(live_sim PRIVATE SDL3::SDL3)
  add_executable(files_tool EXCLUDE_FROM_ALL tests/files_tool.cpp src/core/files.cpp src/core/zip.cpp src/core/platform.cpp src/core/worker.cpp)
  target_include_directories(files_tool PRIVATE src)
  target_compile_definitions(files_tool PRIVATE CATUI_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_link_libraries(files_tool PRIVATE SDL3::SDL3)
  add_executable(saves_tool EXCLUDE_FROM_ALL tests/saves_tool.cpp src/library/save_sets.cpp src/core/profiles.cpp src/core/kept.cpp src/core/json.cpp src/core/zip.cpp src/core/platform.cpp src/core/worker.cpp)
  target_include_directories(saves_tool PRIVATE src)
  target_compile_definitions(saves_tool PRIVATE CATUI_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_link_libraries(saves_tool PRIVATE SDL3::SDL3)
endif()
