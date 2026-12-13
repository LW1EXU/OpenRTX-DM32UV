##
## CMakeLists.txt for board hrc7000_dm32uv (Baofeng DM-32UV — HR_C7000 / CK803S)
##

# Directory with header files for this board's chip
set(MIOSIX_CHIP_INC ${CMAKE_CURRENT_SOURCE_DIR}/arch/chip/hr_c7000)

# Linker script options
set(MIOSIX_LINKER_SCRIPT_LIST
    unikernel.ld
)
set(MIOSIX_DEFAULT_LINKER_SCRIPT unikernel.ld)

# Board-specific sources
set(MIOSIX_BOARD_SRC
    ${MIOSIX_BOARD_INC}/boot.cpp
    ${MIOSIX_BOARD_INC}/interfaces-impl/bsp.cpp
)

# Board name, and the DW timer clock: the Baofeng bootloader leaves APB at
# 84 MHz (RadioFoundry docs/spec/hardware-dm32.md 1.1, 17), the HD2 runs it at
# 42 MHz. Public flags: the application sees the same value.
set(MIOSIX_BOARD_C_FLAGS -D_BOARD_HRC7000_DM32UV -DHRC7000_TIMER_HZ=84000000u)
set(MIOSIX_BOARD_CXX_FLAGS -D_BOARD_HRC7000_DM32UV -DHRC7000_TIMER_HZ=84000000u)

# Flashing goes through the Baofeng bootloader (PTT + SK1 at power on), with
# the project's own installer, so no PROGRAM_CMDLINE here.
