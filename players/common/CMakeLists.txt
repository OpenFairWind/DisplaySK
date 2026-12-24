# DisplaySK players for the Raspberry Pi: the mast display firmware's UI + Signal K client in
# plain C, on the console (DRM/KMS, fbdev) or on the Pi's desktop (SDL).
#
#   cmake -S players/common -B build -DPLAYER_BOARD=raspberry-pi "-DPLAYER_BACKENDS=drm;sdl;fbdev"
#
# Each players/raspberry-pi*/build.sh sets the options for its board. The players for macOS,
# Linux, Windows, Android, iOS and iPadOS are one Qt application: players/qt.
cmake_minimum_required(VERSION 3.16)
project(displaysk_player C)

set(PLAYER_BACKENDS "sdl" CACHE STRING "back-ends to build: sdl;drm;fbdev")
include(${CMAKE_CURRENT_LIST_DIR}/core.cmake)

add_executable(displaysk-player src/main.c)
list(GET PLAYER_BACKENDS 0 FIRST_BACKEND)
player_add_core(displaysk-player ${FIRST_BACKEND})
player_add_console(displaysk-player "${PLAYER_BACKENDS}")

if("sdl" IN_LIST PLAYER_BACKENDS)
  find_package(SDL2 REQUIRED)
  if(TARGET SDL2::SDL2)
    target_link_libraries(displaysk-player PRIVATE SDL2::SDL2)
  else()
    target_include_directories(displaysk-player PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(displaysk-player PRIVATE ${SDL2_LIBRARIES})
  endif()
  target_sources(displaysk-player PRIVATE src/backend_sdl.c)
  target_compile_definitions(displaysk-player PRIVATE PLAYER_HAS_SDL)
endif()

install(TARGETS displaysk-player RUNTIME DESTINATION bin)
