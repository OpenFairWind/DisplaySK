# DisplaySK player: the mast display firmware's UI + Signal K client on a computer.
#
#   cmake -S players/common -B build -DPLAYER_BOARD=macos-arm64 -DPLAYER_BACKENDS=sdl
#
# Each players/<name>/build.sh sets the options for its platform.
cmake_minimum_required(VERSION 3.16)
project(displaysk_player C)

set(PLAYER_BOARD "player" CACHE STRING "board name sent in the announce")
set(PLAYER_BACKENDS "sdl" CACHE STRING "back-ends to build: sdl;drm;fbdev")
set(PLAYER_DEFAULT_BACKEND "" CACHE STRING "back-end used without --backend (default: the first built)")
set(PLAYER_DEFAULT_NET "auto" CACHE STRING "auto|system|networkmanager")
set(PLAYER_DEFAULT_FULLSCREEN 0 CACHE STRING "1: full screen by default (sdl)")
set(PLAYER_DEFAULT_TURN_WINDOW 0 CACHE STRING "1: the window turns with a portrait layout (sdl, desktops)")
option(PLAYER_BUNDLE_SDL "build SDL2 from source (static) instead of using the system one" OFF)
set(LVGL_DIR "" CACHE PATH "LVGL v9.6.0 source tree (default: downloaded)")
set(CJSON_DIR "" CACHE PATH "cJSON source tree (default: downloaded)")
set(MBEDTLS_DIR "" CACHE PATH "mbedTLS 3.6 release source tree (default: downloaded)")
set(PLAYER_VERSION "0.5.0")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(FW ${ROOT}/firmware/main)

include(FetchContent)
if(NOT LVGL_DIR)
  FetchContent_Declare(lvgl GIT_REPOSITORY https://github.com/lvgl/lvgl.git GIT_TAG v9.6.0 GIT_SHALLOW TRUE)
  FetchContent_GetProperties(lvgl)
  if(NOT lvgl_POPULATED)
    FetchContent_Populate(lvgl)
  endif()
  set(LVGL_DIR ${lvgl_SOURCE_DIR})
endif()
if(NOT CJSON_DIR)
  FetchContent_Declare(cjson GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git GIT_TAG v1.7.19 GIT_SHALLOW TRUE)
  FetchContent_GetProperties(cjson)
  if(NOT cjson_POPULATED)
    FetchContent_Populate(cjson)
  endif()
  set(CJSON_DIR ${cjson_SOURCE_DIR})
endif()

# mbedTLS 3.6 LTS, the branch in ESP-IDF 5.5: the release archive has its generated
# sources (the git tree needs Python and Perl to make them). Static, on every target.
if(NOT MBEDTLS_DIR)
  FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
    URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
  FetchContent_GetProperties(mbedtls)
  if(NOT mbedtls_POPULATED)
    FetchContent_Populate(mbedtls)
  endif()
  set(MBEDTLS_DIR ${mbedtls_SOURCE_DIR})
endif()
file(GLOB MBEDTLS_SRC ${MBEDTLS_DIR}/library/*.c)
add_library(player_mbedtls STATIC ${MBEDTLS_SRC})
target_include_directories(player_mbedtls PUBLIC ${MBEDTLS_DIR}/include PRIVATE ${MBEDTLS_DIR}/library)
target_compile_definitions(player_mbedtls PUBLIC MBEDTLS_USER_CONFIG_FILE="${CMAKE_CURRENT_LIST_DIR}/shim/mbedtls_user.h")
if(NOT MSVC)
  target_compile_options(player_mbedtls PRIVATE -w)
endif()
if(WIN32)
  target_link_libraries(player_mbedtls PUBLIC ws2_32 bcrypt)
endif()

# ------------------------------------------------------------------ LVGL --
# Same configuration as the host simulator (host-test/sim/run.sh), with 32-bit
# colour (XRGB8888 = the framebuffer / texture format).
set(LV_DEFS
  LV_CONF_SKIP LV_USE_STDLIB_MALLOC=LV_STDLIB_CLIB LV_COLOR_FORMAT_DEFAULT=LV_COLOR_FORMAT_XRGB8888 LV_USE_FONT_COMPRESSED=1
  LV_FONT_MONTSERRAT_20=1 LV_FONT_MONTSERRAT_28=1 LV_FONT_MONTSERRAT_40=1 LV_FONT_MONTSERRAT_48=1
  LV_USE_CHECK_ARG=1 LV_LVGL_H_INCLUDE_SIMPLE
  # the splash screen (firmware/main/splash.c), as in firmware/sdkconfig.defaults
  LV_USE_LODEPNG=1 LV_USE_BMP=1 LV_USE_GIF=1 LV_GIF_MAX_WIDTH=1920 LV_USE_FS_MEMFS=1 LV_FS_MEMFS_LETTER=77
  LV_ASSERT_USE_CUSTOM_INCLUDE=1 "LV_ASSERT_CUSTOM_INCLUDE=\"player_assert.h\"")
file(GLOB_RECURSE LV_SRC ${LVGL_DIR}/src/*.c)
list(FILTER LV_SRC EXCLUDE REGEX "/src/drivers/|/src/libs/|/draw/(nxp|renesas|sdl|vg_lite|opengles|dave2d|espressif|eve|nema|dma2d|ppa)/|/osal/lv_(pthread|freertos|rtthread|windows|cmsis|sdl2|mqx|linux)")
# back in: the PNG and GIF decoders the splash screen uses (the BMP one is in src/image/)
file(GLOB LV_IMG_LIBS ${LVGL_DIR}/src/libs/lodepng/*.c ${LVGL_DIR}/src/libs/gif/*.c)
list(APPEND LV_SRC ${LV_IMG_LIBS})
add_library(lvgl STATIC ${LV_SRC})
target_include_directories(lvgl PUBLIC ${LVGL_DIR} ${CMAKE_CURRENT_LIST_DIR}/src)
target_compile_definitions(lvgl PUBLIC ${LV_DEFS})
if(NOT MSVC)
  target_compile_options(lvgl PRIVATE -w)
endif()

# ------------------------------------------------------------- the player --
set(FW_SRC ${FW}/ui.c ${FW}/widgets.c ${FW}/settings_ui.c ${FW}/keynav.c ${FW}/layout.c ${FW}/sk_client.c
           ${FW}/sk_access.c ${FW}/sk_url.c ${FW}/sk_pin.c ${FW}/sk_tls.c ${FW}/hid_boot.c
           ${FW}/splash.c ${FW}/splash_img.c ${FW}/splash_store.c ${FW}/splash_logo.c)
file(GLOB FONTS ${FW}/fonts/*.c)
set(SHIM_SRC shim/plat.c shim/shim_rtos.c shim/shim_nvs.c shim/shim_conn.c shim/shim_ws.c shim/shim_http.c shim/shim_mdns.c shim/shim_partition.c)
set(SRC src/main.c src/player_config.c src/net_player.c src/nm_parse.c src/blit.c src/test_hook.c)

add_executable(displaysk-player ${SRC} ${SHIM_SRC} ${FW_SRC} ${FONTS} ${CJSON_DIR}/cJSON.c)
target_include_directories(displaysk-player PRIVATE src shim shim/include ${FW} ${CJSON_DIR})
target_compile_definitions(displaysk-player PRIVATE
  PLAYER_BOARD="${PLAYER_BOARD}" PLAYER_VERSION="${PLAYER_VERSION}"
  PLAYER_DEFAULT_NET="${PLAYER_DEFAULT_NET}" PLAYER_DEFAULT_FULLSCREEN=${PLAYER_DEFAULT_FULLSCREEN}
  PLAYER_DEFAULT_TURN_WINDOW=${PLAYER_DEFAULT_TURN_WINDOW})
target_link_libraries(displaysk-player PRIVATE lvgl player_mbedtls)
if(NOT MSVC)
  target_compile_options(displaysk-player PRIVATE -Wall -Wno-unused-parameter)
  # every firmware source sees the player's sdkconfig.h, as ESP-IDF's does
  set_source_files_properties(${FW_SRC} PROPERTIES COMPILE_OPTIONS "-include;sdkconfig.h")
else()
  set_source_files_properties(${FW_SRC} PROPERTIES COMPILE_OPTIONS "/FIsdkconfig.h")
endif()

list(GET PLAYER_BACKENDS 0 FIRST_BACKEND)
if(NOT PLAYER_DEFAULT_BACKEND)
  set(PLAYER_DEFAULT_BACKEND ${FIRST_BACKEND})
endif()
target_compile_definitions(displaysk-player PRIVATE PLAYER_DEFAULT_BACKEND="${PLAYER_DEFAULT_BACKEND}")

if("sdl" IN_LIST PLAYER_BACKENDS)
  if(PLAYER_BUNDLE_SDL)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_SDL2MAIN ON CACHE BOOL "" FORCE)
    set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
    set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
    set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
    set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
    set(SDL_POWER OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(sdl2 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-2.30.11 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(sdl2)
    target_link_libraries(displaysk-player PRIVATE SDL2::SDL2-static)
    if(APPLE)
      # SDL's video code calls IOKit (display info, sleep assertions); normally pulled in by joystick/haptic, off here
      target_link_libraries(displaysk-player PRIVATE "-framework IOKit")
    endif()
  else()
    find_package(SDL2 REQUIRED)
    if(TARGET SDL2::SDL2)
      target_link_libraries(displaysk-player PRIVATE SDL2::SDL2)
    else()
      target_include_directories(displaysk-player PRIVATE ${SDL2_INCLUDE_DIRS})
      target_link_libraries(displaysk-player PRIVATE ${SDL2_LIBRARIES})
    endif()
  endif()
  target_sources(displaysk-player PRIVATE src/backend_sdl.c)
  target_compile_definitions(displaysk-player PRIVATE PLAYER_HAS_SDL)
endif()

if("drm" IN_LIST PLAYER_BACKENDS OR "fbdev" IN_LIST PLAYER_BACKENDS)
  target_sources(displaysk-player PRIVATE src/input_evdev.c src/evdev_keys.c)
  target_compile_definitions(displaysk-player PRIVATE PLAYER_HAS_EVDEV)
endif()
if("drm" IN_LIST PLAYER_BACKENDS)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(DRM REQUIRED IMPORTED_TARGET libdrm)
  target_link_libraries(displaysk-player PRIVATE PkgConfig::DRM)
  target_sources(displaysk-player PRIVATE src/backend_drm.c)
  target_compile_definitions(displaysk-player PRIVATE PLAYER_HAS_DRM)
endif()
if("fbdev" IN_LIST PLAYER_BACKENDS)
  target_sources(displaysk-player PRIVATE src/backend_fbdev.c)
  target_compile_definitions(displaysk-player PRIVATE PLAYER_HAS_FBDEV)
endif()
if(NOT WIN32)
  target_sources(displaysk-player PRIVATE src/supervisor.c)
endif()

find_package(Threads REQUIRED)
target_link_libraries(displaysk-player PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(displaysk-player PRIVATE ws2_32 iphlpapi)
  if(MINGW)
    target_link_options(displaysk-player PRIVATE -static)
  endif()
elseif(NOT APPLE)
  target_link_libraries(displaysk-player PRIVATE m)
endif()

install(TARGETS displaysk-player RUNTIME DESTINATION bin)
