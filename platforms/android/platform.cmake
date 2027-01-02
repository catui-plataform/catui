# Android build settings
if(ANDROID_ABI STREQUAL "armeabi-v7a")  # all 32 bit CPUs with Android 9 support these, but the NDK doesn't use them by default
  foreach(one catui catui_media catui_party)
    target_compile_options(${one} PRIVATE -mcpu=cortex-a7 -mfpu=neon-vfpv4)
  endforeach()
endif()
# Android only installs files named like libraries. Executables find the others next to them.
target_link_libraries(catui PRIVATE log nativewindow)
target_sources(catui PRIVATE ${CMAKE_CURRENT_LIST_DIR}/launcher.cpp ${CMAKE_CURRENT_LIST_DIR}/haptics.cpp ${CMAKE_CURRENT_LIST_DIR}/folders.cpp ${CMAKE_CURRENT_LIST_DIR}/underlay.cpp ${CMAKE_CURRENT_LIST_DIR}/screen_rate.cpp ${CMAKE_CURRENT_LIST_DIR}/device_status.cpp ${CMAKE_CURRENT_LIST_DIR}/discord_link.cpp)
target_link_options(catui PRIVATE "LINKER:-rpath,$ORIGIN")
target_link_libraries(catui_media PRIVATE log)
set_target_properties(catui_program PROPERTIES OUTPUT_NAME catui)
set_target_properties(catui_program catui_media catui_party PROPERTIES PREFIX lib SUFFIX .so LINK_FLAGS "-Wl,-rpath,'$ORIGIN'")
