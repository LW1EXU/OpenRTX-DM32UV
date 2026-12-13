/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HR_C7000 DesignWare SSI master, polled.  Register map and the per-byte
 * sequence (TX not full, write DR, TX empty, not busy, read DR) follow
 * RadioFoundry docs/spec/hardware-dm32.md 3.2 (MIT).
 */

#include <errno.h>
#include "spi_hrc7000.h"

#define REG(base, off) (*(volatile uint32_t *)((base) + (off)))
#define CTRLR0(b) REG(b, 0x00)
#define CTRLR1(b) REG(b, 0x04)
#define SSIENR(b) REG(b, 0x08)
#define SER(b) REG(b, 0x10)
#define BAUDR(b) REG(b, 0x14)
#define TXFTLR(b) REG(b, 0x18)
#define RXFTLR(b) REG(b, 0x1C)
#define SR(b) REG(b, 0x28)
#define IMR(b) REG(b, 0x2C)
#define DMACR(b) REG(b, 0x4C)
#define DR(b) REG(b, 0x60)

#define SR_BUSY 0x01u
#define SR_TFNF 0x02u           /* TX FIFO not full */
#define SR_TFE 0x04u            /* TX FIFO empty */

#define CTRLR0_8BIT_MODE0 0x07u /* 8-bit frames, mode 0, transmit and receive */
#define SPINS 100000u           /* about 1 ms at 168 MHz before giving up */

static inline uintptr_t base_of(const struct spiDevice *dev)
{
    return (uintptr_t)dev->priv;
}

static int wait_sr(uintptr_t base, uint32_t mask, uint32_t want)
{
    for (uint32_t n = SPINS; n != 0; n--) {
        if ((SR(base) & mask) == want)
            return 0;
    }

    return -ETIMEDOUT;
}

void spiHrc7000_init(const struct spiDevice *dev, const uint16_t clkDiv)
{
    uintptr_t base = base_of(dev);

    spi_init(dev);
    SSIENR(base) = 0;
    CTRLR0(base) = CTRLR0_8BIT_MODE0;
    CTRLR1(base) = 0;
    BAUDR(base) = clkDiv;
    TXFTLR(base) = 0;
    RXFTLR(base) = 0;
    IMR(base) = 0;
    DMACR(base) = 0;
    SER(base) = 0;
    SSIENR(base) = 1;
}

void spiHrc7000_terminate(const struct spiDevice *dev)
{
    uintptr_t base = base_of(dev);

    SER(base) = 0;
    SSIENR(base) = 0;
    spi_terminate(dev);
}

int spiHrc7000_transfer(const struct spiDevice *dev, const void *txBuf,
                        void *rxBuf, const size_t size)
{
    uintptr_t base = base_of(dev);
    const uint8_t *tx = (const uint8_t *)txBuf;
    uint8_t *rx = (uint8_t *)rxBuf;
    int ret = 0;

    SER(base) = 1;

    for (size_t i = 0; i < size; i++) {
        ret = wait_sr(base, SR_TFNF, SR_TFNF);
        if (ret < 0)
            break;

        DR(base) = (tx != NULL) ? tx[i] : 0xFFu;

        ret = wait_sr(base, SR_TFE, SR_TFE);
        if (ret == 0)
            ret = wait_sr(base, SR_BUSY, 0);
        if (ret < 0)
            break;

        uint8_t b = (uint8_t)DR(base);
        if (rx != NULL)
            rx[i] = b;
    }

    SER(base) = 0;
    return ret;
}
