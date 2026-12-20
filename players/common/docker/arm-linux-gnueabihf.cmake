# CMake toolchain: 32-bit Raspberry Pi OS (armhf) from a Debian bookworm host
# with the armhf cross compiler and libraries:
#   dpkg --add-architecture armhf && apt-get update
#   apt-get install crossbuild-essential-armhf libdrm-dev:armhf
# The binary is ARMv7 (Debian armhf): it runs on the Pi Zero 2 W, Pi 3, 4 and 5,
# not on the ARMv6 Pi Zero W / Pi 1.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)
set(CMAKE_FIND_ROOT_PATH /usr/arm-linux-gnueabihf /usr/lib/arm-linux-gnueabihf)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
# pkg-config: the armhf .pc files only
set(ENV{PKG_CONFIG_LIBDIR} /usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig)
set(ENV{PKG_CONFIG_PATH} "")
