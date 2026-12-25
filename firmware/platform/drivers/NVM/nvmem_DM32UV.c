/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Baofeng DM-32UV nonvolatile memory: the 16 MB SPI NOR data flash on SPI0,
 * chip select on PTA18 (RadioFoundry docs/spec/hardware-dm32.md 3.2, 10).
 *
 * Almost all of that chip belongs to the radio's own firmware: its codeplug,
 * the factory calibration, fonts, the contact database, and further areas
 * other open firmwares use from 0x700000 up.  OpenRTX keeps only its settings
 * and VFO here, in an emulated EEPROM inside a 64 KB window at 0xFE0000 that
 * was erased in this radio's backup and that no known firmware uses.  Writes
 * and erases outside the window are refused below the W25Qx driver, whatever
 * the caller asks; reads may go anywhere (the calibration, later).
 */

#include <errno.h>
#include <pthread.h>
#include <string.h>
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include "core/nvmem_access.h"
#include "core/nvmem_device.h"
#include "core/crc.h"
#include "core/utils.h"
#include "drivers/NVM/W25Qx.h"
#include "drivers/NVM/eeep.h"
#include "drivers/SPI/spi_hrc7000.h"
#include "hwconfig.h"
#include "pinmap.h"

#define FLASH_SIZE 0x1000000u /* 16 MB */
#define WINDOW_BASE 0xFE0000u /* the only area OpenRTX writes */
#define WINDOW_SIZE 0x10000u  /* 64 KB */
#define EEEP_SIZE 0x8000u     /* 8 sectors for the emulated EEPROM (0xFE0000-0xFE7FFF) */
#define SAT_FLASH_BASE (WINDOW_BASE + EEEP_SIZE) /* 0xFE8000-0xFEFFFF (32 KB protected) */
#define SAT_FLASH_SIZE 0x8000u
#define SAT_SECTOR_SIZE 0x1000u
#define SPI_CLK_DIV 4u        /* 84 MHz APB / 4 = 21 MHz (RF 10) */

/* Records in the emulated EEPROM */
#define REC_VFO 0x0001u
#define REC_SETTINGS 0x0002u
#define REC_VFO_B 0x0003u
#define REC_MAGIC 0x4D32u /* "2M": a record written by this driver */

static pthread_mutex_t flashMutex;
SPI_HRC7000_DEVICE_DEFINE(flashSpi, SPI0_HRC7000_BASE, &flashMutex)

static const struct W25QxCfg flashCfg = {
    .spi = &flashSpi,
    .cs = { FLASH_CS },
};

W25Qx_DEVICE_DEFINE(flashChip, flashCfg) EEEP_DEVICE_DEFINE(eeep)

    static bool inWindow(uint32_t addr, size_t len)
{
    return (addr >= WINDOW_BASE) && (len <= WINDOW_SIZE)
        && ((addr - WINDOW_BASE) <= (WINDOW_SIZE - len));
}

static int guard_read(const struct nvmDevice *dev, uint32_t addr, void *data,
                      size_t len)
{
    (void)dev;

    if ((addr >= FLASH_SIZE) || (len > (FLASH_SIZE - addr)))
        return -EINVAL;

    return nvm_devRead(&flashChip, addr, data, len);
}

static int guard_write(const struct nvmDevice *dev, uint32_t addr,
                       const void *data, size_t len)
{
    (void)dev;

    if (!inWindow(addr, len))
        return -EPERM;

    return nvm_devWrite(&flashChip, addr, data, len);
}

static int guard_erase(const struct nvmDevice *dev, uint32_t addr, size_t size)
{
    (void)dev;

    if (!inWindow(addr, size))
        return -EPERM;

    return nvm_devErase(&flashChip, addr, size);
}

static const struct nvmOps guardOps = {
    .read = guard_read,
    .write = guard_write,
    .erase = guard_erase,
    .sync = NULL,
};

static const struct nvmDevice dataFlash = {
    .priv = NULL,
    .ops = &guardOps,
    .info = &W25Qx_info,
};

static const struct nvmPartition dataFlashParts[] = {
    {
        .offset = WINDOW_BASE, /* emulated EEPROM: settings and VFO */
        .size = EEEP_SIZE,
    },
};

static const struct nvmDescriptor nvmDevices[] = {
    {
        .name = "Data flash",
        .dev = &dataFlash,
        .baseAddr = 0x00000000,
        .size = FLASH_SIZE,
        .nbPart = ARRAY_SIZE(dataFlashParts),
        .partitions = dataFlashParts,
    },
    {
        .name = "Virtual EEPROM",
        .dev = &eeep,
        .baseAddr = 0x00000000,
        .size = 0xFFFFFFFF, /* no physical size */
        .nbPart = 0,
        .partitions = NULL,
    },
};

const struct nvmTable nvmTab = {
    .areas = nvmDevices,
    .nbAreas = ARRAY_SIZE(nvmDevices),
};

/*
 * Each record is a small header and the structure's bytes.  The header lets a
 * record left by a build with a different structure size, or a damaged one,
 * read as missing, so the defaults are used instead of garbage.
 */
struct recHeader {
    uint16_t magic;
    uint16_t len;
    uint16_t crc;
} __attribute__((packed));

#define REC_MAX 254u /* the emulated EEPROM's limit */

_Static_assert(sizeof(struct recHeader) + sizeof(settings_t) <= REC_MAX,
               "settings_t too large for an emulated EEPROM record");
_Static_assert(sizeof(struct recHeader) + sizeof(channel_t) <= REC_MAX,
               "channel_t too large for an emulated EEPROM record");

/* CRC of what the flash holds for a record, once read or written */
struct recState {
    uint16_t crc;
    bool known;
};

static struct recState settingsState;
static struct recState vfoState;
static struct recState vfoBState;
static bool nvmReady;

static int readRecord(uint16_t id, void *data, size_t len, struct recState *st)
{
    /* The emulated EEPROM copies the whole stored record, whatever its
     * length, so read into a buffer that holds the largest one. */
    uint8_t buf[256];
    struct recHeader hdr;

    if (!nvmReady)
        return -ENODEV;

    memset(buf, 0xFF, sizeof(buf));
    int ret = nvm_read(1, 0, id, buf, sizeof(hdr) + len);
    if (ret < 0)
        return ret;

    memcpy(&hdr, buf, sizeof(hdr));
    if ((hdr.magic != REC_MAGIC) || (hdr.len != len))
        return -EINVAL;

    if (crc_ccitt(buf + sizeof(hdr), len) != hdr.crc)
        return -EIO;

    memcpy(data, buf + sizeof(hdr), len);
    st->crc = hdr.crc;
    st->known = true;
    return 0;
}

static int writeRecord(uint16_t id, const void *data, size_t len,
                       struct recState *st)
{
    uint8_t buf[REC_MAX];
    struct recHeader hdr;

    if (!nvmReady)
        return -ENODEV;

    hdr.magic = REC_MAGIC;
    hdr.len = len;
    hdr.crc = crc_ccitt(data, len);

    /* Unchanged since it was read or last written: spare the flash */
    if (st->known && (hdr.crc == st->crc))
        return 0;

    memcpy(buf, &hdr, sizeof(hdr));
    memcpy(buf + sizeof(hdr), data, len);

    int ret = nvm_write(1, 0, id, buf, sizeof(hdr) + len);
    if (ret == 0) {
        st->crc = hdr.crc;
        st->known = true;
    }

    return ret;
}

void nvm_init()
{
    spiHrc7000_init(&flashSpi, SPI_CLK_DIV);
    W25Qx_init(&flashChip);
    delayUs(200); /* release from power-down, then 160 us (RF 10) */

    settingsState.known = false;
    vfoState.known = false;
    vfoBState.known = false;
    nvmReady = (eeep_init(&eeep, 0, 0) == 0);
}

void nvm_terminate()
{
    eeep_terminate(&eeep);
    W25Qx_terminate(&flashChip);
    spiHrc7000_terminate(&flashSpi);
    nvmReady = false;
}

void nvm_readCalibData(void *buf)
{
    (void)buf;
}

/* Read-only access to any address of the 16 MB data flash (factory calibration
 * at 0xA7000, Baofeng codeplug). Writes and erases remain locked to WINDOW_BASE
 * inside guard_write/guard_erase. */
bool nvm_readDataFlash(uint32_t addr, void *buf, uint32_t len)
{
    if (!nvmReady)
        return false;
    return guard_read(&dataFlash, addr, buf, len) == 0;
}

void nvm_readHwInfo(hwInfo_t *info)
{
    (void)info;
}

int nvm_readVfoChannelData(channel_t *channel)
{
    int ret = readRecord(REC_VFO, channel, sizeof(channel_t), &vfoState);
    return (ret < 0) ? -1 : 0;
}

int nvm_readSettings(settings_t *settings)
{
    int ret = readRecord(REC_SETTINGS, settings, sizeof(settings_t),
                         &settingsState);
    return (ret < 0) ? -1 : 0;
}

int nvm_writeSettings(const settings_t *settings)
{
    int ret = writeRecord(REC_SETTINGS, settings, sizeof(settings_t),
                          &settingsState);
    return (ret < 0) ? -1 : 0;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    int a = writeRecord(REC_VFO, vfo, sizeof(channel_t), &vfoState);
    int b = writeRecord(REC_SETTINGS, settings, sizeof(settings_t),
                        &settingsState);

    return ((a < 0) || (b < 0)) ? -1 : 0;
}

int nvm_readVfoBChannelData(channel_t *channel)
{
    int ret = readRecord(REC_VFO_B, channel, sizeof(channel_t), &vfoBState);
    return (ret < 0) ? -1 : 0;
}

int nvm_writeVfoBChannelData(const channel_t *vfoB)
{
    int ret = writeRecord(REC_VFO_B, vfoB, sizeof(channel_t), &vfoBState);
    return (ret < 0) ? -1 : 0;
}

/* Protected satellite catalog/QTH storage strictly inside 0xFE8000-0xFEFFFF
 * (enforced by both offset bounds and guard_write/guard_erase). */
bool nvm_satRead(uint32_t offset, void *buf, size_t len)
{
    if (!nvmReady || (buf == NULL) || (len == 0u)
        || (offset >= SAT_FLASH_SIZE) || (len > (SAT_FLASH_SIZE - offset)))
        return false;
    return guard_read(&dataFlash, SAT_FLASH_BASE + offset, buf, len) == 0;
}

bool nvm_satWrite(uint32_t offset, const void *buf, size_t len)
{
    if (!nvmReady || (buf == NULL) || (len == 0u)
        || (offset >= SAT_FLASH_SIZE) || (len > (SAT_FLASH_SIZE - offset)))
        return false;

    uint32_t startAddr = SAT_FLASH_BASE + offset;
    uint32_t endAddr   = startAddr + (uint32_t)len;
    uint32_t firstSec  = startAddr & ~(SAT_SECTOR_SIZE - 1u);
    uint32_t lastSec   = (endAddr - 1u) & ~(SAT_SECTOR_SIZE - 1u);

    for (uint32_t sec = firstSec; sec <= lastSec; sec += SAT_SECTOR_SIZE) {
        if (guard_erase(&dataFlash, sec, SAT_SECTOR_SIZE) != 0)
            return false;
    }

    return guard_write(&dataFlash, startAddr, buf, len) == 0;
}
