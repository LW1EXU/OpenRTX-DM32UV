/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Satellite catalog & QTH persistence in protected flash 0xFE8000-0xFEFFFF
 * with built-in active amateur satellite defaults and CRC-16 integrity check.
 */
#include "core/sat_store.h"
#include "core/crc.h"
#include <string.h>

#define SAT_STORE_MAGIC   0x53415431u /* "SAT1" */
#define SAT_STORE_VERSION 1u

typedef struct {
    uint32_t  magic;
    uint16_t  version;
    uint16_t  count;
    uint16_t  crc;
    uint16_t  reserved;
    sat_qth_t qth;
    sat_entry_t sats[SAT_MAX_COUNT];
} sat_blob_t;

static sat_blob_t storeBlob;
static bool storeInited = false;

/* Built-in active amateur satellites (FM voice, APRS ARISS, telemetry beacons).
 * Users update TLEs over USB anytime with tools/satelites-keps.py --celestrak. */
static const sat_entry_t defaultSats[] = {
    {
        .name = "ISS FM",
        .noradId = 25544u,
        .dlHz = 437800000u,
        .ulHz = 145990000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 51.6400, 120.0000, 0.0006500, 90.0000, 270.0000, 15.50100000, 0.0001200 }
    },
    {
        .name = "ISS APRS",
        .noradId = 25544u,
        .dlHz = 145825000u,
        .ulHz = 145825000u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED | SAT_FLAG_APRS,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 51.6400, 120.0000, 0.0006500, 90.0000, 270.0000, 15.50100000, 0.0001200 }
    },
    {
        .name = "SO-50",
        .noradId = 27607u,
        .dlHz = 436795000u,
        .ulHz = 145850000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 64.5570, 210.0000, 0.0085000, 140.0000, 220.0000, 14.76500000, 0.0000600 }
    },
    {
        .name = "AO-91",
        .noradId = 43017u,
        .dlHz = 145960000u,
        .ulHz = 435250000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 97.6500, 45.0000, 0.0250000, 200.0000, 160.0000, 14.82000000, 0.0000800 }
    },
    {
        .name = "IO-117",
        .noradId = 56992u,
        .dlHz = 435310000u,
        .ulHz = 435310000u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED | SAT_FLAG_RX_ONLY,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 97.4500, 60.0000, 0.0012000, 100.0000, 260.0000, 15.16000000, 0.0000900 }
    },
    {
        .name = "PO-101",
        .noradId = 43678u,
        .dlHz = 145900000u,
        .ulHz = 437500000u,
        .txCtcssX10 = 1413u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 97.8000, 180.0000, 0.0015000, 75.0000, 285.0000, 14.88000000, 0.0000500 }
    },
    {
        .name = "SONATE-2",
        .noradId = 59112u,
        .dlHz = 145825000u,
        .ulHz = 145825000u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED | SAT_FLAG_APRS,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 97.4200, 100.0000, 0.0011000, 120.0000, 240.0000, 15.18000000, 0.0001000 }
    },
    {
        .name = "RS-44 BCN",
        .noradId = 44909u,
        .dlHz = 435605000u,
        .ulHz = 0u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED | SAT_FLAG_RX_ONLY,
        .reserved = 0u,
        .keps = { 2026u, 358.5, 82.5200, 300.0000, 0.0218000, 180.0000, 180.0000, 12.79700000, 0.0000100 }
    },
};

static uint16_t computeBlobCrc(const sat_blob_t *b)
{
    const uint8_t *payload = (const uint8_t *)&b->qth;
    size_t len = sizeof(sat_blob_t) - offsetof(sat_blob_t, qth);
    return crc_ccitt(payload, len);
}

static void initDefaultQth(sat_qth_t *q)
{
    memset(q, 0, sizeof(*q));
    q->locMode        = 0u;           /* Auto GPS with manual/last fallback */
    q->minElDeg       = 5u;
    q->manLatMicroDeg = -34603722;    /* Buenos Aires (GF05tj) sensible default */
    q->manLonMicroDeg = -58381592;
    q->manAltM        = 25;
    q->hasLastGps     = false;
    q->tleYear        = 2026u;
    q->tleDay         = 358u;
}

void sat_store_loadDefaults(void)
{
    size_t n = sizeof(defaultSats) / sizeof(defaultSats[0]);
    if (n > SAT_MAX_COUNT) n = SAT_MAX_COUNT;
    memset(storeBlob.sats, 0, sizeof(storeBlob.sats));
    memcpy(storeBlob.sats, defaultSats, n * sizeof(sat_entry_t));
    storeBlob.magic   = SAT_STORE_MAGIC;
    storeBlob.version = SAT_STORE_VERSION;
    storeBlob.count   = (uint16_t)n;
}

void sat_store_init(void)
{
    if (storeInited)
        return;

    /* Read directly into static BSS buffer to avoid placing a >3 KB struct on thread stack */
    memset(&storeBlob, 0, sizeof(storeBlob));
    bool ok = nvm_satRead(0u, &storeBlob, sizeof(storeBlob))
           && (storeBlob.magic == SAT_STORE_MAGIC)
           && (storeBlob.version == SAT_STORE_VERSION)
           && (storeBlob.count <= SAT_MAX_COUNT)
           && (storeBlob.crc == computeBlobCrc(&storeBlob));

    if (!ok) {
        memset(&storeBlob, 0, sizeof(storeBlob));
        initDefaultQth(&storeBlob.qth);
        sat_store_loadDefaults();
    }
    storeInited = true;
}

bool sat_store_save(void)
{
    if (!storeInited)
        sat_store_init();
    storeBlob.magic   = SAT_STORE_MAGIC;
    storeBlob.version = SAT_STORE_VERSION;
    storeBlob.crc     = computeBlobCrc(&storeBlob);
    return nvm_satWrite(0u, &storeBlob, sizeof(storeBlob));
}

size_t sat_store_count(void)
{
    if (!storeInited)
        sat_store_init();
    return storeBlob.count;
}

const sat_entry_t *sat_store_get(size_t idx)
{
    if (!storeInited)
        sat_store_init();
    if (idx >= storeBlob.count)
        return NULL;
    return &storeBlob.sats[idx];
}

bool sat_store_set(size_t idx, const sat_entry_t *entry)
{
    if (!storeInited)
        sat_store_init();
    if (entry == NULL || idx >= SAT_MAX_COUNT)
        return false;
    storeBlob.sats[idx] = *entry;
    storeBlob.sats[idx].name[SAT_NAME_LEN - 1u] = '\0';
    if (idx >= storeBlob.count)
        storeBlob.count = (uint16_t)(idx + 1u);
    return true;
}

void sat_store_clear(void)
{
    if (!storeInited)
        sat_store_init();
    storeBlob.count = 0u;
    memset(storeBlob.sats, 0, sizeof(storeBlob.sats));
}

bool sat_store_add(const sat_entry_t *entry)
{
    if (!storeInited)
        sat_store_init();
    if (entry == NULL || storeBlob.count >= SAT_MAX_COUNT)
        return false;
    return sat_store_set(storeBlob.count, entry);
}

void sat_store_getQth(sat_qth_t *out)
{
    if (!storeInited)
        sat_store_init();
    if (out != NULL)
        *out = storeBlob.qth;
}

void sat_store_setQth(const sat_qth_t *qth)
{
    if (!storeInited)
        sat_store_init();
    if (qth != NULL)
        storeBlob.qth = *qth;
}

bool sat_maidenhead_to_latlon(const char *grid, int32_t *latMicroDeg, int32_t *lonMicroDeg)
{
    if (grid == NULL || latMicroDeg == NULL || lonMicroDeg == NULL)
        return false;
    size_t len = strlen(grid);
    if (len < 4u)
        return false;

    char c0 = (grid[0] >= 'a' && grid[0] <= 'z') ? (char)(grid[0] - 'a' + 'A') : grid[0];
    char c1 = (grid[1] >= 'a' && grid[1] <= 'z') ? (char)(grid[1] - 'a' + 'A') : grid[1];
    char c2 = grid[2];
    char c3 = grid[3];
    if (c0 < 'A' || c0 > 'R' || c1 < 'A' || c1 > 'R' || c2 < '0' || c2 > '9' || c3 < '0' || c3 > '9')
        return false;

    double lon = -180.0 + (c0 - 'A') * 20.0 + (c2 - '0') * 2.0;
    double lat = -90.0  + (c1 - 'A') * 10.0 + (c3 - '0') * 1.0;

    if (len >= 6u) {
        char c4 = (grid[4] >= 'A' && grid[4] <= 'Z') ? (char)(grid[4] - 'A' + 'a') : grid[4];
        char c5 = (grid[5] >= 'A' && grid[5] <= 'Z') ? (char)(grid[5] - 'A' + 'a') : grid[5];
        if (c4 < 'a' || c4 > 'x' || c5 < 'a' || c5 > 'x')
            return false;
        lon += (c4 - 'a') * (2.0 / 24.0) + (1.0 / 24.0);
        lat += (c5 - 'a') * (1.0 / 24.0) + (0.5 / 24.0);
    } else {
        lon += 1.0;
        lat += 0.5;
    }

    *latMicroDeg = (int32_t)(lat * 1000000.0);
    *lonMicroDeg = (int32_t)(lon * 1000000.0);
    return true;
}

#ifndef PLATFORM_DM32UV
/* Linux / unit-test in-RAM backing store for 32 KB satellite flash partition */
static uint8_t linuxSatFlash[32768];
static bool    linuxSatFlashInited = false;

bool nvm_satRead(uint32_t offset, void *buf, size_t len)
{
    if (!linuxSatFlashInited) {
        memset(linuxSatFlash, 0xFF, sizeof(linuxSatFlash));
        linuxSatFlashInited = true;
    }
    if (offset + len > sizeof(linuxSatFlash))
        return false;
    memcpy(buf, linuxSatFlash + offset, len);
    return true;
}

bool nvm_satWrite(uint32_t offset, const void *buf, size_t len)
{
    if (!linuxSatFlashInited) {
        memset(linuxSatFlash, 0xFF, sizeof(linuxSatFlash));
        linuxSatFlashInited = true;
    }
    if (offset + len > sizeof(linuxSatFlash))
        return false;
    memcpy(linuxSatFlash + offset, buf, len);
    return true;
}
#endif
