/*
 * Linker script for the Baofeng DM-32UV (HR_C7000 / CK803S).
 * Compiles Miosix as a unikernel: all RAM for the kernel + kernelspace app,
 * no process pool. GPL v2+ with the Miosix linking exception.
 *
 * Memory map (RadioFoundry docs/spec/hardware-dm32.md 2, 13.2):
 *   flash  the application area the Baofeng bootloader writes and starts:
 *          0x0300C000 up to the end of the 1 MB program flash. The bootloader
 *          below it (0x03000000..0x0300C000) is never written. The bootloader
 *          jumps to the first byte, so Reset_Handler (.isr_vector) is first.
 *   ram    all 288 KB of SRAM, 0x10000..0x58000. Nothing of the bootloader's
 *          is needed once it has jumped to the application.
 *
 * The generic Miosix script (included below) defines the sections and
 * symbols; the board only gives MEMORY and the tunables.
 */

/* IRQ stack: CK803S has a single SP; interrupts nest on it */
_irq_stack_size = 1024;

MEMORY
{
    flash(rx) : ORIGIN = 0x0300C000, LENGTH = 0xF4000   /* 976 KB */
    ram(wx)   : ORIGIN = 0x00010000, LENGTH = 0x48000   /* 288 KB */
}

INCLUDE ldscripts/miosix-flash-ram.ld
