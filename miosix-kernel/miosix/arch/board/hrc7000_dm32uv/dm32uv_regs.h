/***************************************************************************
 *   Register and pin map shared by the Baofeng DM-32UV board files.        *
 *   GPL v2+ with the Miosix linking exception.                            *
 *                                                                          *
 *   Hardware facts are from RadioFoundry docs/spec/hardware-dm32.md (MIT), *
 *   cited as "RF <section>". Values marked "measured" there were taken on  *
 *   a DM-32UV.                                                             *
 ***************************************************************************/

#pragma once

#define DM32_REG(addr)        (*(volatile unsigned int*)(addr))

// System, clock and pad-mux block (RF 1.1, 5.1)
#define DM32_SYS_SOFT_RSTN    DM32_REG(0x11000000u)
#define DM32_CLK_CTRL         DM32_REG(0x11000004u) // b0/b1 PLL resets, b2/b3 clock source, b30 switch done, b31 lock
#define DM32_CLK_PLL          DM32_REG(0x11000010u)
#define DM32_CLK_DIV          DM32_REG(0x11000024u) // b0 CPU:AHB, b3:1 AHB:APB
#define DM32_CLK_USB_SDIO     DM32_REG(0x11000028u)
#define DM32_CLK_GATES        DM32_REG(0x1100002Cu)
#define DM32_LCSFC_BAUDR      DM32_REG(0x11000030u) // XIP flash SCLK divider
#define DM32_QUAD_ENABLE      DM32_REG(0x1100005Cu) // b0 quad mode, b24 input sample delay

#define DM32_CLK_CTRL_ON_OSC  0x0Cu                 // b2/b3 set: the clocks still come from the 24 MHz crystal
#define DM32_CLK_CTRL_LOCK    (1u << 31)
#define DM32_CLK_CTRL_SWITCH  (1u << 30)

// XIP flash controller settings: as the Baofeng bootloader leaves them (single bit, divider 4), and ours (quad,
// divider 2). The ROM and the bootloader can't read the flash at divider 2, so every reset puts the slow ones back
// first (RF 1.1, measured).
#define DM32_QUAD_SLOW        0x00000000u
#define DM32_BAUDR_SLOW       4u
#define DM32_QUAD_FAST        0x01000001u
#define DM32_BAUDR_FAST       2u

// Flash cache controller (RF 1.3)
#define DM32_CACHE_CTRL       DM32_REG(0xE000F000u)
#define DM32_CACHE_INV        DM32_REG(0xE000F004u)
#define DM32_CACHE_REGION     DM32_REG(0xE000F008u)

// Watchdog (RF 3.5)
#define DM32_WDT_LOCK         DM32_REG(0x14010000u)
#define DM32_WDT_EN           DM32_REG(0x14010010u)
#define DM32_WDT_KEY          0x5ADA7200u

// GPIO banks, DesignWare APB GPIO: DR +0x00, DDR +0x04 (1 = output) (RF 3.9)
#define DM32_GPIOA_DR         DM32_REG(0x14020000u)
#define DM32_GPIOA_DDR        DM32_REG(0x14020004u)
#define DM32_GPIOB_DR         DM32_REG(0x14100000u)
#define DM32_GPIOB_DDR        DM32_REG(0x14100004u)

#define DM32_PWR_LATCH        (1u << 17)  // PTA17: high = keep the power on (RF 6.5)
#define DM32_LED_GREEN        (1u << 0)   // PTB0, high = on (RF 5)
#define DM32_LED_RED          (1u << 1)   // PTB1, high = on
#define DM32_UHF_PA           (1u << 3)   // PTB3, high = UHF PA selected
#define DM32_VHF_PA           (1u << 23)  // PTB23, high = VHF PA selected

// DAC: channel B drives the PA (RF 3.8)
#define DM32_DAC_PD_CTRL      DM32_REG(0x140F0000u) // bit n = 1 powers channel n down
#define DM32_DAC_DATA_B       DM32_REG(0x140F000Cu)

// UART0, the programming cable (16550 style, RF 3.1). Its receive line is also the PTT input (RF 6.2)
#define DM32_UART0_RBR        DM32_REG(0x14030000u)
#define DM32_UART0_THR        DM32_REG(0x14030000u)
#define DM32_UART0_DLL        DM32_REG(0x14030000u)
#define DM32_UART0_DLH        DM32_REG(0x14030004u)
#define DM32_UART0_FCR        DM32_REG(0x14030008u)
#define DM32_UART0_LCR        DM32_REG(0x1403000Cu)
#define DM32_UART0_LSR        DM32_REG(0x14030014u)
#define DM32_UART_LSR_DR      0x01u
#define DM32_UART_LSR_THRE    0x20u
