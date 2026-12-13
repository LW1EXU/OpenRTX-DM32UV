/***************************************************************************
 *   Boot-time memory and clock initialisation for the Baofeng DM-32UV      *
 *   (HR_C7000 / CK803S).  GPL v2+ with the Miosix linking exception.       *
 *                                                                          *
 *   IRQmemoryAndClockInit() is called from the cpu Reset_Handler before    *
 *   .data/.bss are set up, so it must not touch initialised globals, and   *
 *   it runs from flash, so it leaves the XIP flash controller alone (that  *
 *   is done from RAM in bsp.cpp).                                          *
 *                                                                          *
 *   The Baofeng bootloader jumps to the first byte of the application at   *
 *   0x0300C000 with the PLL already running: CPU 168 MHz, APB 84 MHz       *
 *   (RF 1.1, 17: measured). Reprogramming a PLL the CPU runs from is not   *
 *   safe, so the PLL is set up only when the clocks still come from the    *
 *   24 MHz crystal (a boot without the bootloader). Either way the APB,    *
 *   and with it the DW timers (HRC7000_TIMER_HZ), ends up at 84 MHz.       *
 ***************************************************************************/

#include "interfaces/arch_registers.h"
#include "dm32uv_regs.h"

namespace miosix {

static_assert(HRC7000_TIMER_HZ==84000000u,"the DM-32UV runs the timers at APB = 84 MHz");

/// Busy wait for a CLK_CTRL flag, bounded: a PLL that never locks must not hang
/// the boot (the radio would then stay on the crystal, slow but alive).
static bool clkWait(unsigned int mask)
{
    for(unsigned int i=0;i<200000u;i++)
        if(DM32_CLK_CTRL & mask) return true;
    return false;
}

void IRQmemoryAndClockInit()
{
    //Keep the power on first: the knob only powers the radio while the
    //firmware holds PTA17 high (RF 6.5)
    DM32_GPIOA_DR |=DM32_PWR_LATCH;
    DM32_GPIOA_DDR|=DM32_PWR_LATCH;

    //Transmitter safe state: both PA selects low, PA drive (DAC B) at 0 and
    //powered down (RF 5.1, "board_rf_safe")
    DM32_GPIOB_DR &=~(DM32_UHF_PA|DM32_VHF_PA);
    DM32_GPIOB_DDR|=DM32_UHF_PA|DM32_VHF_PA;
    DM32_DAC_DATA_B=0;
    DM32_DAC_PD_CTRL|=(1u<<1);

    //Watchdog off: whether the bootloader leaves it running is unknown (RF 3.5)
    DM32_WDT_LOCK=DM32_WDT_KEY;
    DM32_WDT_EN=0;
    DM32_WDT_LOCK=0;

    if((DM32_CLK_CTRL & DM32_CLK_CTRL_ON_OSC)==DM32_CLK_CTRL_ON_OSC)
    {
        //Still on the crystal: PLL 24 MHz x 28 / 2 / 2 = 168 MHz, APB = 84 MHz
        //(RF 1.1 steps 1, 4-10)
        DM32_SYS_SOFT_RSTN=0x180;
        DM32_CLK_PLL=(DM32_CLK_PLL & 0xFF000000u)
                    | (1u<<18)    //refdiv 1
                    | (28u<<6)    //fbdiv 28
                    | (2u<<3)     //postdiv1 2
                    | 2u;         //postdiv2 2
        DM32_CLK_USB_SDIO=(7u<<16) | 6u;
        DM32_CLK_DIV=(DM32_CLK_DIV & ~0xFu) | 0x2u; //CPU:AHB 1:1, APB = AHB/2
        DM32_CLK_CTRL|=0x3u;                        //release the PLL resets
        if(clkWait(DM32_CLK_CTRL_LOCK))
        {
            DM32_CLK_CTRL&=~(1u<<2);
            DM32_CLK_CTRL&=~(1u<<3);                //system clock from the PLL
            clkWait(DM32_CLK_CTRL_SWITCH);
        }
    }

    DM32_CLK_GATES=0xFFFFFFFFu; //all peripheral clocks on (RF 1.1 step 11)
}

} //namespace miosix
