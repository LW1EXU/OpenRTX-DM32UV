# SPDX-License-Identifier: GPL-3.0-or-later
#
# Prueba mínima de arranque de la placa miosix hrc7000_dm32uv: LED verde e
# impresión por UART0 cada segundo. Sirve para validar el arranque, el reloj
# del sistema y la consola antes de compilar OpenRTX.
#
#   cmake -S tests/arranque -B build_arranque -G Ninja -DMIOSIX_KPATH=<miosix-kernel/miosix>
cmake_minimum_required(VERSION 3.21)

set(MIOSIX_KPATH "${CMAKE_CURRENT_SOURCE_DIR}/../../miosix-kernel/miosix"
    CACHE PATH "Path to the miosix kernel tree")
set(CMAKE_TOOLCHAIN_FILE ${MIOSIX_KPATH}/cmake/Toolchains/gcc-csky.cmake)
set(CMAKE_BUILD_TYPE "Release")

project(PruebaArranqueDm32uv C CXX ASM)

set(MIOSIX_BOARD hrc7000_dm32uv)
set(MIOSIX_USER_CONFIG_PATH ${MIOSIX_KPATH}/config)
add_subdirectory(${MIOSIX_KPATH} miosix EXCLUDE_FROM_ALL)

add_executable(arranque main.cpp)
miosix_link_target(arranque)
