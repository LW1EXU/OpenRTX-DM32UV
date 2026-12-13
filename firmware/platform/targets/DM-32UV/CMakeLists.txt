# SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# OpenRTX for the Baofeng DM-32UV (HR_C7000 / CK803S), on the miosix board
# hrc7000_dm32uv.  Full FM + M17 + D-Star firmware (no DMR).
cmake_minimum_required(VERSION 3.21)

set(MIOSIX_KPATH "${CMAKE_CURRENT_SOURCE_DIR}/../../../../miosix-kernel/miosix"
    CACHE PATH "Path to the miosix kernel tree")
set(CMAKE_TOOLCHAIN_FILE ${MIOSIX_KPATH}/cmake/Toolchains/gcc-csky.cmake)
set(CMAKE_BUILD_TYPE "Release")

project(OpenRtxDm32uv C CXX ASM)

set(MIOSIX_BOARD hrc7000_dm32uv)
set(MIOSIX_USER_CONFIG_PATH ${MIOSIX_KPATH}/config)

add_subdirectory(${MIOSIX_KPATH} miosix EXCLUDE_FROM_ALL)

# OpenRTX repo root: this dir is <root>/platform/targets/DM-32UV, so up 3.
set(ORTX ${CMAKE_SOURCE_DIR}/../../..)

# --- Hardware-agnostic OpenRTX core -----------------------------------------
set(ORTX_CORE
    ${ORTX}/openrtx/src/core/state.c
    ${ORTX}/openrtx/src/core/threads.c
    ${ORTX}/openrtx/src/core/battery.c
    ${ORTX}/openrtx/src/core/graphics.c
    ${ORTX}/openrtx/src/core/input.c
    ${ORTX}/openrtx/src/core/utils.c
    ${ORTX}/openrtx/src/core/queue.c
    ${ORTX}/openrtx/src/core/chan.c
    ${ORTX}/openrtx/src/core/gps.c
    ${ORTX}/openrtx/src/core/cps.c
    ${ORTX}/openrtx/src/core/crc.c
    ${ORTX}/openrtx/src/core/datetime.c
    ${ORTX}/openrtx/src/core/openrtx.c
    ${ORTX}/openrtx/src/core/data_conversion.c
    ${ORTX}/openrtx/src/core/nvmem_access.c
    ${ORTX}/openrtx/src/core/memory_profiling.cpp
    ${ORTX}/openrtx/src/core/audio_path.cpp
    ${ORTX}/openrtx/src/core/audio_stream.c
    ${ORTX}/openrtx/src/core/audio_codec.c
    ${ORTX}/openrtx/src/core/dsp.cpp
    ${ORTX}/openrtx/src/core/voicePromptUtils.c
    ${ORTX}/openrtx/src/core/reflectors.c
    ${ORTX}/openrtx/src/protocols/APRS/aprs.c)

# --- Default UI -------------------------------------------------------------
set(ORTX_UI
    ${ORTX}/openrtx/src/ui/default/ui.c
    ${ORTX}/openrtx/src/ui/default/ui_main.c
    ${ORTX}/openrtx/src/ui/default/ui_menu.c
    ${ORTX}/openrtx/src/ui/default/ui_strings.c)

# --- DM-32UV platform and board drivers -------------------------------------
set(ORTX_DM32UV
    ${ORTX}/platform/targets/DM-32UV/platform.c
    ${ORTX}/platform/targets/DM-32UV/hwconfig.c
    ${ORTX}/platform/drivers/display/ST7789V_DM32UV.c
    ${ORTX}/platform/drivers/keyboard/keyboard_DM32UV.cpp
    ${ORTX}/platform/drivers/backlight/backlight_DM32UV.cpp
    ${ORTX}/platform/drivers/GPIO/gpio_hrc7000.cpp
    ${ORTX}/platform/mcu/HR_C7000/drivers/rtc_hd2.c
    ${ORTX}/platform/mcu/HR_C7000/drivers/i2c_hrc7000.c
    ${ORTX}/platform/drivers/ADC/adcHrc7000.c
    ${ORTX}/platform/drivers/SPI/spi_hrc7000.c
    ${ORTX}/platform/drivers/NVM/W25Qx.c
    ${ORTX}/platform/drivers/NVM/eeep.c
    ${ORTX}/platform/drivers/NVM/nvmem_DM32UV.c
    ${ORTX}/platform/drivers/NVM/baofeng_cal.c
    ${ORTX}/platform/drivers/GPS/nmea_rbuf.c
    ${ORTX}/platform/drivers/GPS/gps_DM32UV.c
    ${ORTX}/platform/mcu/HR_C7000/drivers/delays.cpp)

# --- Radio (FD6818 + HR_C7000) & Audio (Mic PCM + Prompt FIFO Speaker) ------
set(ORTX_RADIO
    ${ORTX}/openrtx/src/rtx/rtx.cpp
    ${ORTX}/openrtx/src/rtx/OpMode_FM.cpp
    ${ORTX}/platform/drivers/baseband/radio_DM32UV.cpp
    ${ORTX}/platform/drivers/baseband/hrc7000_dm32.cpp
    ${ORTX}/platform/drivers/baseband/afcap_diag.cpp
    ${ORTX}/platform/drivers/baseband/fsk4Hrc7000.c
    ${ORTX}/platform/drivers/baseband/fd6818/fd6818.c
    ${ORTX}/platform/drivers/baseband/fd6818/fd6818_setup_b.c
    ${ORTX}/platform/drivers/baseband/fd6818/rfbus.c
    ${ORTX}/platform/drivers/baseband/fd6818/subaudio.c
    ${ORTX}/platform/drivers/audio/audio_DM32UV.cpp
    ${ORTX}/platform/drivers/audio/inputStream_HD2.cpp
    ${ORTX}/platform/drivers/audio/outputStream_DM32UV.cpp)

# --- M17 (HR_C7000 HW 4FSK TX + 8 kHz Softmodem RX + Fixed-Point Codec2) ---
set(ORTX_M17
    ${ORTX}/openrtx/src/rtx/OpMode_M17.cpp
    ${ORTX}/openrtx/src/protocols/M17/DSP.cpp
    ${ORTX}/openrtx/src/protocols/M17/Golay.cpp
    ${ORTX}/openrtx/src/protocols/M17/MetaText.cpp
    ${ORTX}/openrtx/src/protocols/M17/Callsign.cpp
    ${ORTX}/openrtx/src/protocols/M17/FrameEncoder.cpp
    ${ORTX}/openrtx/src/protocols/M17/FrameDecoder.cpp
    ${ORTX}/openrtx/src/protocols/M17/LinkSetupFrame.cpp
    ${ORTX}/platform/drivers/baseband/Modulator_HRC7000.cpp
    ${ORTX}/platform/drivers/baseband/Demodulator_HRC7000.cpp
    ${ORTX}/platform/targets/DM-32UV/codec2_fixed/codec2_fixed_3200.c
    ${ORTX}/platform/targets/DM-32UV/codec2_fixed/codec2_dm32uv.c)

# --- D-Star DV (GMSK FM-RAM TX + 8 kHz Softmodem RX + Fixed-Point AMBE2400) -
set(ORTX_DSTAR
    ${ORTX}/openrtx/src/rtx/OpMode_DSTAR.cpp
    ${ORTX}/openrtx/src/protocols/DSTAR/air/air_softmodem.c
    ${ORTX}/openrtx/src/protocols/DSTAR/dmr/ambe/ambeFec.c
    ${ORTX}/openrtx/src/protocols/DSTAR/mbe/mbe_dsp.c
    ${ORTX}/openrtx/src/protocols/DSTAR/mbe/mbe_est.c
    ${ORTX}/openrtx/src/protocols/DSTAR/mbe/mbe_synth.c
    ${ORTX}/openrtx/src/protocols/DSTAR/mbe/mbe_tab.c
    ${ORTX}/openrtx/src/protocols/DSTAR/dstar/ambe2400.c
    ${ORTX}/openrtx/src/protocols/DSTAR/dstar/ambe_wire.c
    ${ORTX}/openrtx/src/protocols/DSTAR/dstar/dv_frame.c
    ${ORTX}/openrtx/src/protocols/DSTAR/dstar/dv_stream.c)

set(ORTX_STUBS
    ${ORTX}/platform/drivers/stubs/cps_io_stub.c
    ${ORTX}/platform/targets/DM-32UV/dm32uv_stubs.c)

set(ORTX_LIBS
    ${ORTX}/lib/minmea/minmea.c
    ${ORTX}/lib/QRCode/qrcode.c)

add_executable(openrtx_dm32uv
    ${ORTX}/openrtx/src/main.c
    ${ORTX_CORE} ${ORTX_UI} ${ORTX_DM32UV} ${ORTX_RADIO} ${ORTX_M17}
    ${ORTX_DSTAR} ${ORTX_STUBS} ${ORTX_LIBS})

target_include_directories(openrtx_dm32uv PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${ORTX}/openrtx/include
    ${ORTX}/platform
    ${ORTX}/platform/targets/DM-32UV
    ${ORTX}/platform/targets/DM-32UV/codec2_fixed
    ${ORTX}/platform/mcu/HR_C7000
    ${ORTX}/platform/drivers/baseband/fd6818
    ${ORTX}/platform/drivers/NVM
    ${ORTX}/openrtx/src/protocols/DSTAR
    ${ORTX}/openrtx/src/protocols/DSTAR/dstar
    ${ORTX}/openrtx/src/protocols/DSTAR/hal
    ${ORTX}/lib/minmea/include
    ${ORTX}/lib/QRCode/include)

if(NOT DEFINED GIT_VERSION)
    set(GIT_VERSION "dm32uv-dev")
endif()
target_compile_definitions(openrtx_dm32uv PRIVATE
    PLATFORM_DM32UV _MIOSIX FONT_UBUNTU_REGULAR timegm=mktime
    CONFIG_AM_RX=1
    PWM_TIMER_HZ=84000000u I2C_SCL_HCNT=0x61u I2C_SCL_LCNT=0x68u
    "GIT_VERSION=\"${GIT_VERSION}\"")

# Build de diagnóstico: vuelca el audio crudo del discriminador APRS por UART0
# (cmake -DDIAG_AFCAP=ON). Nunca usar en releases.
option(DIAG_AFCAP "Volcar captura AF de APRS RX por UART0" OFF)
if(DIAG_AFCAP)
    target_compile_definitions(openrtx_dm32uv PRIVATE DM32UV_DIAG_AFCAP=1)
endif()

miosix_link_target(openrtx_dm32uv)
