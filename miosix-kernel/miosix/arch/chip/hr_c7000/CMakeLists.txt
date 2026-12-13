##
## CMakeLists.txt for chip hr_c7000 (CK803S core)
##

# CPU microarchitecture
set(MIOSIX_CPU_INC ${CMAKE_CURRENT_SOURCE_DIR}/arch/cpu/cskyv2)

# Multilib directory (used by clang; GCC selects via -mcpu). C-SKY ck803, LE,
# no FPU. TODO: confirm the patched csky-miosix-elf multilib layout at build.
set(MIOSIX_MULTILIB_PATH csky/ck803/nofp)

# Compiler flags for ASM/C/C++/linker. ck803 = 16-GPR C-SKY V2 base, no FPU,
# little-endian (-EL); built for the patched csky-miosix-elf toolchain.
# NOTE: this csky-miosix-elf GCC was configured WITHOUT init_array support
# (-fuse-init-array is unrecognized), so C++ global ctors land in the legacy
# .ctors section. kernel_global_objects.pl is adapted to rename kernel-object
# .ctors -> .miosix_init_array so kernel global ctors still run before the
# kernel starts (the EABI .init_array path ARM uses by default).
# The HD2 is built for ck803se: the CK803S core has the classic DSP extension
# (muls, mulsa), which makes the codec2 encoder about 3% faster, and the
# context switch saves HI/LO for it. This needs the ck803se toolchain
# (recipe: tools/compiler/gcc-15.2.0-mp4.2-csky). The CPU variant is a
# cache variable, so a build with the plain ck803 toolchain can name it:
# -DHD2_MCPU=ck803. The linker needs every object of an image, and the
# toolchain's libraries, to be the same variant.
set(HD2_MCPU "ck803se" CACHE STRING "C-SKY CPU variant for -mcpu")
set(MIOSIX_CPU_FLAGS -mcpu=${HD2_MCPU} -EL)
set(MIOSIX_CHIP_C_FLAGS -D_CHIP_HR_C7000)
set(MIOSIX_CHIP_CXX_FLAGS -D_CHIP_HR_C7000)

# All architecture-specific sources (cpu + chip), like the lpc2000 chip lists
# its cpu (armv4) files. Paths are relative to the miosix source root.
set(MIOSIX_CHIP_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/arch/cpu/cskyv2/cskyv2_context.S
    ${CMAKE_CURRENT_SOURCE_DIR}/arch/cpu/cskyv2/interfaces-impl/cpu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/arch/cpu/cskyv2/interrupts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/arch/chip/hr_c7000/hr_c7000_os_timer.cpp
    ${MIOSIX_CHIP_INC}/interfaces-impl/delays.cpp
    ${MIOSIX_CHIP_INC}/interfaces-impl/poweroff.cpp
)
