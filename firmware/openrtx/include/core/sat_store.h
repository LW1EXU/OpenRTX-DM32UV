/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Persistent satellite catalog & observer QTH storage inside the protected
 * DM-32UV flash window 0xFE8000-0xFEFFFF (upper 32 KB of OpenRTX's 64 KB
 * window; never touches < 0xFE0000 or >= 0xFF0000).
 */
#ifndef SAT_STORE_H
#define SAT_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/sat_sgp4.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SAT_MAX_COUNT    32u
#define SAT_NAME_LEN     12u

#define SAT_FLAG_ENABLED  0x01u
#define SAT_FLAG_APRS     0x02u  /* APRS satellite (uses ARISS digipath + Bell 202 RX) */
#define SAT_FLAG_RX_ONLY  0x04u  /* Downlink beacon/telemetry only (TX blocked) */

typedef struct {
    char     name[SAT_NAME_LEN]; /* Null-terminated, e.g. "ISS FM", "SO-50" */
    uint32_t noradId;
    uint32_t dlHz;               /* Nominal Downlink RX frequency, Hz */
    uint32_t ulHz;               /* Nominal Uplink TX frequency, Hz (0 = RX-only) */
    uint16_t txCtcssX10;         /* TX CTCSS tone in tenths of Hz (e.g. 670 = 67.0 Hz, 0 = off) */
    uint8_t  flags;              /* SAT_FLAG_* bitmask */
    uint8_t  reserved;
    sat_keps_t keps;
} sat_entry_t;

typedef struct {
    uint8_t  locMode;        /* 0 = Auto GPS (fallback manual/last), 1 = Manual QTH */
    uint8_t  minElDeg;       /* Minimum pass max-elevation filter (default 5 deg) */
    int32_t  manLatMicroDeg; /* Manual QTH latitude (deg * 1e6, default Buenos Aires -34.6037) */
    int32_t  manLonMicroDeg; /* Manual QTH longitude (deg * 1e6, default -58.3816) */
    int16_t  manAltM;        /* Manual altitude in meters */
    int32_t  gpsLatMicroDeg; /* Last valid GPS fix latitude */
    int32_t  gpsLonMicroDeg; /* Last valid GPS fix longitude */
    int16_t  gpsAltM;        /* Last valid GPS altitude */
    bool     hasLastGps;
    uint16_t tleYear;        /* Year of last TLE load (e.g. 2026) */
    uint16_t tleDay;         /* Day-of-year of last TLE load */
} sat_qth_t;

/* Initialize SatStore: reads 0xFE8000-0xFEFFFF if valid CRC, else loads built-in defaults */
void sat_store_init(void);

/* Save current QTH + satellite table to protected flash window 0xFE8000-0xFEFFFF */
bool sat_store_save(void);

/* Reset catalog to built-in amateur satellites (keeps QTH) */
void sat_store_loadDefaults(void);

/* Accessors */
size_t sat_store_count(void);
const sat_entry_t *sat_store_get(size_t idx);
bool sat_store_set(size_t idx, const sat_entry_t *entry);
void sat_store_clear(void);
bool sat_store_add(const sat_entry_t *entry);

void sat_store_getQth(sat_qth_t *out);
void sat_store_setQth(const sat_qth_t *qth);

/* Update cached GPS fix silently without invalidating UI pass cache revision */
void sat_store_updateGpsCache(int32_t latMicroDeg, int32_t lonMicroDeg, int16_t altM);

/* True if the last GPS position is far from the saved one: worth a flash write */
bool sat_store_gpsNeedsSave(void);

/* Monotonic counter incremented whenever catalog or user QTH settings change */
uint32_t sat_store_revision(void);

/* Convert 4- or 6-char Maidenhead Grid (e.g. "GF05tj") to center lat/lon microdegrees */
bool sat_maidenhead_to_latlon(const char *grid, int32_t *latMicroDeg, int32_t *lonMicroDeg);

/* Platform flash hooks (DM-32UV implements inside 0xFE8000-0xFEFFFF; Linux uses RAM) */
bool nvm_satRead(uint32_t offset, void *buf, size_t len);
bool nvm_satWrite(uint32_t offset, const void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* SAT_STORE_H */
