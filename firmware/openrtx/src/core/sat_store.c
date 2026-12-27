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
#define SAT_STORE_VERSION 2u
/* Revision of the built-in frequencies. It goes in a field that older firmware reads
 * and ignores: the saved catalog keeps working if the user goes back to one. */
#define SAT_STORE_PROFILES 1u

typedef struct {
    uint32_t  magic;
    uint16_t  version;
    uint16_t  count;
    uint16_t  crc;
    uint16_t  profiles;
    sat_qth_t qth;
    sat_entry_t sats[SAT_MAX_COUNT];
} sat_blob_t;

static sat_blob_t storeBlob;
static bool storeInited = false;
static uint32_t storeRev = 1u;
static int32_t savedGpsLat = 0;      /* GPS position held by the flash */
static int32_t savedGpsLon = 0;

/* Built-in amateur satellites that a handheld can use, with orbital data from
 * CelesTrak and frequencies from AMSAT and ARISS. This table is written by
 * tools/satelites-keps.py --actualizar-firmware: do not edit it by hand. */
#define DEFAULT_TLE_YEAR 2026u
#define DEFAULT_TLE_DAY  360u
static const sat_entry_t defaultSats[] = {
    {
        .name = "ISS FM",
        .noradId = 25544u,
        .dlHz = 437800000u,
        .ulHz = 145990000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 360.66968306, 51.6322, 67.3895, 0.0006566, 170.3643, 189.7473, 15.50007816, 0.00010664 }
    },
    {
        .name = "ISS APRS",
        .noradId = 25544u,
        .dlHz = 437825000u,
        .ulHz = 437825000u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED | SAT_FLAG_APRS,
        .reserved = 0u,
        .keps = { 2026u, 360.66968306, 51.6322, 67.3895, 0.0006566, 170.3643, 189.7473, 15.50007816, 0.00010664 }
    },
    {
        .name = "SO-50",
        .noradId = 27607u,
        .dlHz = 436795000u,
        .ulHz = 145850000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 361.12296149, 64.5519, 251.8856, 0.0064219, 226.4736, 133.1024, 14.83413778, 4.8902e-05 }
    },
    {
        .name = "AO-123",
        .noradId = 61781u,
        .dlHz = 435400000u,
        .ulHz = 145850000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 361.13569302, 97.2702, 228.0681, 0.0012490, 342.3867, 17.6944, 15.38398876, 0.00013599 }
    },
    {
        .name = "AO-91",
        .noradId = 43017u,
        .dlHz = 145960000u,
        .ulHz = 435250000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 360.86454907, 97.4410, 224.1469, 0.0144150, 22.2610, 338.4794, 15.15311610, 0.00016707 }
    },
    {
        .name = "PO-101",
        .noradId = 43678u,
        .dlHz = 145900000u,
        .ulHz = 437500000u,
        .txCtcssX10 = 1413u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 360.99085347, 98.1234, 205.7182, 0.0010103, 253.2457, 106.7657, 15.01099345, 0.00016215484 }
    },
    {
        .name = "SO-131",
        .noradId = 101101u,
        .dlHz = 436888000u,
        .ulHz = 145925000u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 360.78236648, 97.4321, 68.9458, 0.0000017, 86.4009, 273.7228, 15.20072452, 0.00031767383 }
    },
    {
        .name = "RS95S",
        .noradId = 67291u,
        .dlHz = 436950000u,
        .ulHz = 145920000u,
        .txCtcssX10 = 670u,
        .flags = SAT_FLAG_ENABLED,
        .reserved = 0u,
        .keps = { 2026u, 360.86528974, 97.3747, 74.5023, 0.0008469, 39.0159, 321.1691, 15.30996518, 0.00023560093 }
    },
    {
        .name = "SONATE-2",
        .noradId = 59112u,
        .dlHz = 145825000u,
        .ulHz = 145825000u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED | SAT_FLAG_APRS,
        .reserved = 0u,
        .keps = { 2026u, 360.44835141, 97.5605, 165.6202, 0.0003733, 208.8816, 151.2245, 15.81037913, 0.00037624004 }
    },
    {
        .name = "RS-44 BCN",
        .noradId = 44909u,
        .dlHz = 435605000u,
        .ulHz = 0u,
        .txCtcssX10 = 0u,
        .flags = SAT_FLAG_ENABLED | SAT_FLAG_RX_ONLY,
        .reserved = 0u,
        .keps = { 2026u, 360.87530118, 82.5198, 211.6605, 0.0218291, 53.9880, 308.1239, 12.79751110, 1.8537628e-05 }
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
    q->tleYear        = DEFAULT_TLE_YEAR;
    q->tleDay         = DEFAULT_TLE_DAY;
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
    storeBlob.qth.tleYear = DEFAULT_TLE_YEAR;
    storeBlob.qth.tleDay  = DEFAULT_TLE_DAY;
    storeRev++;
}

/* Satellites that no longer have anything an FM radio can use */
static bool isRetired(uint32_t noradId)
{
    return noradId == 53109u; /* IO-117: GMSK digipeater, not heard any more */
}

/* Bring a saved catalog up to date with the built-in one: orbital data only if newer
 * than what the user loaded. With profiles, frequencies and new satellites too. */
static void mergeBuiltins(bool profiles)
{
    if (profiles) {
        size_t n = 0u;
        for (size_t i = 0u; i < storeBlob.count; ++i) {
            if (!isRetired(storeBlob.sats[i].noradId))
                storeBlob.sats[n++] = storeBlob.sats[i];
        }
        memset(&storeBlob.sats[n], 0, (SAT_MAX_COUNT - n) * sizeof(sat_entry_t));
        storeBlob.count = (uint16_t)n;
    }

    for (size_t d = 0u; d < sizeof(defaultSats) / sizeof(defaultSats[0]); ++d) {
        const sat_entry_t *def = &defaultSats[d];
        double defJd = sat_epoch_to_jd(def->keps.epochYear, def->keps.epochDay);
        bool present = false;
        for (size_t i = 0u; i < storeBlob.count; ++i) {
            sat_entry_t *e = &storeBlob.sats[i];
            if (e->noradId != def->noradId)
                continue;
            if (defJd > sat_epoch_to_jd(e->keps.epochYear, e->keps.epochDay))
                e->keps = def->keps;
            if (((e->flags ^ def->flags) & SAT_FLAG_APRS) != 0u)
                continue;
            present = true;
            if (profiles) {
                e->dlHz       = def->dlHz;
                e->ulHz       = def->ulHz;
                e->txCtcssX10 = def->txCtcssX10;
                e->flags      = def->flags;
            }
        }
        if (!present && profiles && storeBlob.count < SAT_MAX_COUNT)
            storeBlob.sats[storeBlob.count++] = *def;
    }
}

void sat_store_init(void)
{
    if (storeInited)
        return;

    /* Read directly into static BSS buffer to avoid placing a >3 KB struct on thread stack */
    memset(&storeBlob, 0, sizeof(storeBlob));
    bool readOk = nvm_satRead(0u, &storeBlob, sizeof(storeBlob))
               && (storeBlob.magic == SAT_STORE_MAGIC)
               && (storeBlob.count <= SAT_MAX_COUNT)
               && (storeBlob.crc == computeBlobCrc(&storeBlob));

    if (readOk && storeBlob.version == SAT_STORE_VERSION) {
        /* Up-to-date catalog in flash: a new firmware may have newer orbits */
        mergeBuiltins(storeBlob.profiles < SAT_STORE_PROFILES);
    } else if (readOk && storeBlob.version == 1u) {
        /* Migrate user's saved QTH/MinEl from v0.4.0 while replacing placeholder TLEs */
        sat_qth_t savedQth = storeBlob.qth;
        memset(&storeBlob, 0, sizeof(storeBlob));
        storeBlob.qth = savedQth;
        sat_store_loadDefaults();
    } else {
        memset(&storeBlob, 0, sizeof(storeBlob));
        initDefaultQth(&storeBlob.qth);
        sat_store_loadDefaults();
    }
    savedGpsLat = storeBlob.qth.gpsLatMicroDeg;
    savedGpsLon = storeBlob.qth.gpsLonMicroDeg;
    storeInited = true;
}

bool sat_store_save(void)
{
    if (!storeInited)
        sat_store_init();
    storeBlob.magic   = SAT_STORE_MAGIC;
    storeBlob.version = SAT_STORE_VERSION;
    storeBlob.profiles = SAT_STORE_PROFILES;
    storeBlob.crc     = computeBlobCrc(&storeBlob);
    if (!nvm_satWrite(0u, &storeBlob, sizeof(storeBlob)))
        return false;
    savedGpsLat = storeBlob.qth.gpsLatMicroDeg;
    savedGpsLon = storeBlob.qth.gpsLonMicroDeg;
    return true;
}

bool sat_store_gpsNeedsSave(void)
{
    if (!storeInited || !storeBlob.qth.hasLastGps)
        return false;
    int64_t dLat = (int64_t)storeBlob.qth.gpsLatMicroDeg - savedGpsLat;
    int64_t dLon = (int64_t)storeBlob.qth.gpsLonMicroDeg - savedGpsLon;
    return (dLat > 100000) || (dLat < -100000) || (dLon > 100000) || (dLon < -100000);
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
    storeRev++;
    return true;
}

void sat_store_clear(void)
{
    if (!storeInited)
        sat_store_init();
    storeBlob.count = 0u;
    memset(storeBlob.sats, 0, sizeof(storeBlob.sats));
    storeRev++;
}

bool sat_store_add(const sat_entry_t *entry)
{
    if (!storeInited)
        sat_store_init();
    if (entry == NULL)
        return false;
    /* Sent again because the answer was lost: do not add it twice */
    for (size_t i = 0u; i < storeBlob.count; ++i) {
        if (storeBlob.sats[i].noradId == entry->noradId
            && strncmp(storeBlob.sats[i].name, entry->name, SAT_NAME_LEN) == 0)
            return sat_store_set(i, entry);
    }
    if (storeBlob.count >= SAT_MAX_COUNT)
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
    if (qth != NULL) {
        storeBlob.qth = *qth;
        storeRev++;
    }
}

void sat_store_updateGpsCache(int32_t latMicroDeg, int32_t lonMicroDeg, int16_t altM)
{
    if (!storeInited)
        sat_store_init();
    storeBlob.qth.gpsLatMicroDeg = latMicroDeg;
    storeBlob.qth.gpsLonMicroDeg = lonMicroDeg;
    storeBlob.qth.gpsAltM        = altM;
    storeBlob.qth.hasLastGps     = true;
}

uint32_t sat_store_revision(void)
{
    return storeRev;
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
