/***************************************************************************
 *   Board settings for the Baofeng DM-32UV (HR_C7000 / CK803S).            *
 *   GPL v2+ with the Miosix linking exception.                            *
 ***************************************************************************/

#pragma once

/**
 * \internal
 * Versioning for board_settings.h for out of git tree projects
 */
#define BOARD_SETTINGS_VERSION 300

namespace miosix {

/**
 * \addtogroup Settings
 * \{
 */

/// Clock frequencies as the Baofeng bootloader leaves them (RadioFoundry
/// docs/spec/hardware-dm32.md 1.1, 17). The os_timer and delays use
/// HRC7000_TIMER_HZ (set by the board CMakeLists); these are informational.
constexpr unsigned int peripheralFrequency=84000000; ///< APB, DW_apb_timers input clk
constexpr unsigned int cpuFrequency=168000000;       ///< CK803S core

/// UART0 console (the programming cable)
const unsigned int SERIAL_PORT_SPEED=115200;

/// Size of stack for main(). The C library is stack-heavy (iprintf ~1.5 KB)
const unsigned int MAIN_STACK_SIZE=4*1024;

/// \def OS_TIMER_MODEL_UNIFIED
/// The custom os_timer (hr_c7000_os_timer.cpp) drives both wakeup and
/// preemption through IRQosTimerSetInterrupt().
#define OS_TIMER_MODEL_UNIFIED

/**
 * \}
 */

} //namespace miosix
