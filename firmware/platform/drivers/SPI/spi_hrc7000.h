/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SPI_HRC7000_H
#define SPI_HRC7000_H

#include <stdint.h>
#include "peripherals/spi.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Polled driver for the HR_C7000 SPI masters (DesignWare SSI): 8-bit frames,
 * mode 0, one byte at a time.  Chip selects are GPIOs driven by the device
 * driver (as W25Qx does), so the controller's own select (SER) only gates the
 * clock and is raised for the length of each transfer.
 */

#define SPI0_HRC7000_BASE 0x140A0000u /* the DM-32UV data flash */

/**
 * Transfer function, used through spi_transfer() and friends.
 */
int spiHrc7000_transfer(const struct spiDevice *dev, const void *txBuf,
                        void *rxBuf, const size_t size);

/**
 * Instantiate an HR_C7000 SPI master.
 *
 * @param name: device name.
 * @param base: controller base address, e.g. SPI0_HRC7000_BASE.
 * @param mutx: pointer to a mutex for exclusive access, or NULL.
 */
#define SPI_HRC7000_DEVICE_DEFINE(name, base, mutx)                  \
    const struct spiDevice name = { .transfer = spiHrc7000_transfer, \
                                    .priv = (const void *)(base),    \
                                    .mutex = mutx };

/**
 * Set up the controller: 8-bit frames, SPI mode 0, polled, no interrupts.
 * The pad mux must already give the controller its SCLK/MOSI/MISO pads.
 *
 * @param dev: SPI device.
 * @param clkDiv: APB clock divider for SCLK (even, 2 or more).
 */
void spiHrc7000_init(const struct spiDevice *dev, const uint16_t clkDiv);

/**
 * Disable the controller.
 *
 * @param dev: SPI device.
 */
void spiHrc7000_terminate(const struct spiDevice *dev);

#ifdef __cplusplus
}
#endif

#endif /* SPI_HRC7000_H */
