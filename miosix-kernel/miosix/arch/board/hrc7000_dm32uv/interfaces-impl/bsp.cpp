/***************************************************************************
 *   Board support package for the Baofeng DM-32UV (HR_C7000 / CK803S).     *
 *   GPL v2+ with the Miosix linking exception.                            *
 *                                                                          *
 *   Derived from the Ailunce HD2 board (arch/board/hrc7000_hd2). DM-32UV   *
 *   facts are from RadioFoundry docs/spec/hardware-dm32.md, "RF <n>".     *
 *                                                                          *
 *   Provides: IRQbspInit (fast XIP flash, LEDs, UART0 console), bspInit2,  *
 *   shutdown, reboot and the board's IRQsystemReboot. Early clock set-up   *
 *   (IRQmemoryAndClockInit) lives in boot.cpp.                             *
 *                                                                          *
 *   The console is UART0 at 115200 8N1, the programming cable. Its receive *
 *   line is also the PTT input (RF 6.2): the console only transmits.       *
 ***************************************************************************/

#include <sys/ioctl.h>
#include "interfaces/bsp.h"
#include "interfaces_private/bsp_private.h"
#include "interfaces/poweroff.h"
#include "interfaces/arch_registers.h"
#include "kernel/lock.h"
#include "miosix_settings.h"
#include "filesystem/console/console_device.h"
#include "filesystem/devfs/devfs.h"
#include "dm32uv_regs.h"

/// Code that changes the XIP flash controller has to run from SRAM. The
/// generic linker script copies .data.* to SRAM, so a function in a section
/// with that prefix runs from there (same trick as the HD2's .data.hd2ram.*).
#define DM32_RAMFUNC(name) __attribute__((section(".data.dm32ram." name),noinline))

static inline void dm32Barrier() { asm volatile("sync":::"memory"); }

//-----------------------------------------------------------------------------
// XIP flash and cache
//-----------------------------------------------------------------------------

/// The bootloader leaves the program flash in single-bit mode at divider 4:
/// quad mode at divider 2 runs code from flash 3 to 6 times faster (RF 1.1,
/// measured). Then the flash cache: invalidate, write-back 4-way I+D, region
/// 0x03000000 / 8 MB, enable (RF 1.3). Interrupts are off at boot.
extern "C" DM32_RAMFUNC("fast") void dm32_flashFast()
{
    DM32_QUAD_ENABLE=DM32_QUAD_FAST;
    DM32_LCSFC_BAUDR=DM32_BAUDR_FAST;
    dm32Barrier();
    DM32_CACHE_INV=0x1u;
    DM32_CACHE_CTRL=0x04u;
    DM32_CACHE_REGION=0x0300002Du;
    DM32_CACHE_CTRL|=0x1u;
    dm32Barrier();
}

/// Whole-chip soft reset. The ROM and the bootloader read the flash in
/// single-bit mode at divider 4, and the soft reset keeps the divider: put it
/// back first, or the radio stays dark until the battery is pulled (RF 1.1,
/// measured). Call with interrupts off. Never returns.
extern "C" DM32_RAMFUNC("reset") __attribute__((noreturn)) void dm32_softReset()
{
    DM32_QUAD_ENABLE=DM32_QUAD_SLOW;
    DM32_LCSFC_BAUDR=DM32_BAUDR_SLOW;
    dm32Barrier();
    for(unsigned int i=0;i<1000u;i++) asm volatile("");
    DM32_SYS_SOFT_RSTN=0;
    for(;;) { }
}

//-----------------------------------------------------------------------------
// Polled UART0 console
//-----------------------------------------------------------------------------

/// 115200 8N1 at APB 84 MHz: 84e6 / 16 / 115200 = 45.6, divisor 46 (-0.9%,
/// the value RadioFoundry uses on this radio, RF 17). A DesignWare UART drops
/// divisor writes while it is busy receiving, which the PTT line can cause, so
/// read the settings back and retry (RF 3.1).
extern "C" void dm32_dbg_init()
{
    for(unsigned int attempt=0;attempt<100u;attempt++)
    {
        for(unsigned int i=0;i<32u && (DM32_UART0_LSR & DM32_UART_LSR_DR);i++)
            (void)DM32_UART0_RBR;
        DM32_UART0_LCR=0x80u;   //DLAB=1
        DM32_UART0_DLL=46u;
        DM32_UART0_DLH=0u;
        bool ok=(DM32_UART0_DLL & 0xFFu)==46u && (DM32_UART0_DLH & 0xFFu)==0u;
        DM32_UART0_LCR=0x03u;   //8N1, DLAB=0
        ok=ok && (DM32_UART0_LCR & 0xFFu)==0x03u;
        if(ok) break;
        for(unsigned int i=0;i<20000u;i++) asm volatile("");
    }
    DM32_UART0_FCR=0x07u;       //enable and reset both FIFOs
}

extern "C" void dm32_dbg_putc(char c)
{
    for(unsigned int g=0;g<200000u && (DM32_UART0_LSR & DM32_UART_LSR_THRE)==0u;++g) { }
    DM32_UART0_THR=static_cast<unsigned char>(c);
}

extern "C" void dm32_dbg_puts(const char *s)
{
    while(*s) dm32_dbg_putc(*s++);
}

/// Prints "name=0x12345678\r\n" without the C library (usable at boot)
static void dm32_dbg_hex(const char *name, unsigned int v)
{
    static const char digits[]="0123456789abcdef";
    char b[11];
    b[0]='0'; b[1]='x';
    for(int i=0;i<8;i++) b[2+i]=digits[(v>>(28-4*i)) & 0xFu];
    b[10]='\0';
    dm32_dbg_puts(name);
    dm32_dbg_puts("=");
    dm32_dbg_puts(b);
    dm32_dbg_puts("\r\n");
}

//Early-console hook the CPU-layer fault reporter (cskyv2/interrupts.cpp) calls
extern "C" void miosixEarlyConsoleWrite(const char *s) { dm32_dbg_puts(s); }

namespace miosix {

/**
 * Polled console Device on UART0, registered as the default console so
 * stdout/printf and the kernel boot log go to the programming cable. Input is
 * not read: the receive line is the PTT.
 */
class DM32Console : public Device
{
public:
    DM32Console() : Device(Device::STREAM) {}

    ssize_t writeBlock(const void *buffer, size_t size, off_t) override
    {
        const char *p=static_cast<const char*>(buffer);
        for(size_t i=0;i<size;i++) dm32_dbg_putc(p[i]);
        return static_cast<ssize_t>(size);
    }

    ssize_t readBlock(void *, size_t, off_t) override { return 0; }

    void IRQwrite(const char *str) override { dm32_dbg_puts(str); }

    int ioctl(int cmd, void *) override
    {
        return cmd==IOCTL_SYNC ? 0 : -1; //polled TX is synchronous
    }
};

void IRQbspInit()
{
    dm32_flashFast();

    //LEDs (PTB0 green, PTB1 red) as outputs, off
    DM32_GPIOB_DR &=~(DM32_LED_GREEN|DM32_LED_RED);
    DM32_GPIOB_DDR|=DM32_LED_GREEN|DM32_LED_RED;

    dm32_dbg_init();
    dm32_dbg_puts("\r\nOpenRTX DM-32UV: miosix boot\r\n");
    //The clock state, to check the APB = 84 MHz assumption on the radio
    dm32_dbg_hex("CLK_CTRL",DM32_CLK_CTRL);
    dm32_dbg_hex("CLK_PLL",DM32_CLK_PLL);
    dm32_dbg_hex("CLK_DIV",DM32_CLK_DIV);

    IRQsetDefaultConsole(intrusive_ref_ptr<Device>(new DM32Console));
}

void bspInit2()
{
    //Nothing yet (no filesystem)
}

void shutdown()
{
    ioctl(STDOUT_FILENO,IOCTL_SYNC,0);
    FastGlobalIrqLock::lock();
    //Drop the power latch: with the knob turned off this removes the supply
    //and the CPU stops here (RF 6.5)
    DM32_GPIOA_DR&=~DM32_PWR_LATCH;
    for(unsigned int i=0;i<2000000u;i++) asm volatile("");
    //Still running (the knob is on): restart instead of hanging
    dm32_softReset();
}

void reboot()
{
    ioctl(STDOUT_FILENO,IOCTL_SYNC,0);
    FastGlobalIrqLock::lock();
    IRQsystemReboot();
}

/// Overrides the chip's weak default (a jump to the boot ROM entry), which
/// would leave the flash at divider 2 for the ROM
void IRQsystemReboot()
{
    dm32_softReset();
}

} //namespace miosix
