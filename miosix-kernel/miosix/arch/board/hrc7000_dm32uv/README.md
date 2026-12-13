# Miosix board: Baofeng DM-32UV (HR_C7000 / CK803S)

Board layer for the Baofeng DM-32UV handheld. It shares the CPU layer (`arch/cpu/cskyv2`) and the chip layer
(`arch/chip/hr_c7000`) with the Ailunce HD2 board (`hrc7000_hd2`), and is derived from it.

Hardware facts come from RadioFoundry's `docs/spec/hardware-dm32.md` (MIT), cited in the sources as "RF <section>".

## Differences from the HD2 board

| Item | HD2 | DM-32UV |
|---|---|---|
| Firmware base | `0x0300D000` (Dahua IAP) | `0x0300C000` (Baofeng bootloader, jumps to the first byte) |
| SRAM | `0x20000`..`0x4EFC0` | `0x10000`..`0x58000` (all 288 KB) |
| Clocks | PLL set up at boot, APB 42 MHz | PLL left running by the bootloader, APB 84 MHz (`HRC7000_TIMER_HZ`) |
| XIP flash | divider 2 | left in single-bit mode at divider 4; set to quad mode, divider 2, from SRAM |
| Power latch | PTB13 | PTA17 (knob on PTA16) |
| Console | UART0 57600 | UART0 115200, transmit only (the receive line is the PTT) |
| Reboot | jump to the boot ROM | flash controller back to divider 4, then a soft reset |

## Boot

1. `Reset_Handler` (cpu layer), then `IRQmemoryAndClockInit` (`boot.cpp`): power latch, transmitter safe state,
   watchdog off, PLL only if the clocks still come from the crystal, peripheral clock gates on.
2. `IRQbspInit` (`interfaces-impl/bsp.cpp`): XIP flash in quad mode and the flash cache (from SRAM), LEDs, UART0
   console. It prints the clock registers so the 84 MHz assumption can be checked on the radio.

## Flashing

Through the Baofeng bootloader (hold PTT + SK1 while turning the radio on), with the project's installer.
