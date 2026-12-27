/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Live satellite pass scheduler & Doppler RF target controller.
 * Thread-safe bridge between UI (MENU_SAT_LIST / MENU_SAT_TRACK), GPS/RTC,
 * and rtx_task() live Doppler retuning.
 */
#ifndef SAT_TRACKER_H
#define SAT_TRACKER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/datetime.h"
#include "core/gps.h"
#include "core/sat_sgp4.h"
#include "core/sat_store.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t    satIdx;
    char       name[SAT_NAME_LEN];
    uint8_t    flags;
    bool       inProgress;
    bool       hasPass;
    double     aosJd;      /* Exact UTC Julian Date of AOS (0 deg rise) */
    double     losJd;      /* Exact UTC Julian Date of LOS (0 deg set) */
    int32_t    secToAos;   /* <= 0 if pass is live */
    int32_t    secToLos;
    int8_t     curElDeg;
    int8_t     maxElDeg;
    sat_pass_t pass;       /* Cached full pass + sky arc for instant MENU_SAT_TRACK open */
} sat_list_item_t;

typedef struct {
    bool       active;
    uint8_t    satIdx;
    char       name[SAT_NAME_LEN];
    uint8_t    flags;
    bool       usingGps;
    sat_look_t look;
    sat_pass_t pass;
    int32_t    secToAos;
    int32_t    secToLos;
    uint32_t   rxHz;        /* Live Doppler + RIT RX frequency */
    uint32_t   txHz;        /* Live Doppler TX frequency (0 if RX-only) */
    int32_t    ritHz;       /* Manual rotary knob Doppler offset (Hz) */
    uint16_t   txCtcssX10;  /* TX CTCSS tone in tenths of Hz */
} sat_track_snap_t;

typedef struct {
    bool     active;
    bool     isAprs;
    bool     isRxOnly;
    uint32_t rxHz;
    uint32_t txHz;
    uint16_t txCtcssX10;
} sat_rf_target_t;

void sat_tracker_init(void);

/* Compute sorted pass list for all enabled satellites (cached for 1 h in UI) */
size_t sat_tracker_buildPassList(const datetime_t *utcNow, const gps_t *gps,
                                 sat_list_item_t *out, size_t maxItems);

/* Re-sort an existing pass list in-place (0 ms, no SGP4 calls) */
void sat_tracker_sortPassList(sat_list_item_t *items, size_t count);

/* Current elevation of a catalog satellite, rounded to whole degrees. Not
 * thread safe: call it from the UI thread, like the pass list functions. */
bool sat_tracker_getElevation(uint8_t satIdx, const datetime_t *utcNow,
                              const gps_t *gps, int8_t *elDeg);

/* Recompute a single list item (e.g. when one pass finishes LOS) */
void sat_tracker_refreshPassItem(const datetime_t *utcNow, const gps_t *gps,
                                 sat_list_item_t *item);

/* Start / stop live tracking (optional cachedPass avoids recomputing 48 h scan -> instant open) */
bool sat_tracker_start(size_t satIdx, const datetime_t *utcNow, const gps_t *gps);
bool sat_tracker_startWithPass(size_t satIdx, const sat_pass_t *cachedPass,
                               const datetime_t *utcNow, const gps_t *gps);
void sat_tracker_stop(void);
bool sat_tracker_isActive(void);

/* Periodic 1 Hz update (called from ui_thread when tracking is active) */
void sat_tracker_tick(const datetime_t *utcNow, const gps_t *gps);

/* Adjust / reset manual rotary knob Doppler offset (RIT) */
void sat_tracker_nudgeRit(int32_t deltaHz);
void sat_tracker_resetRit(void);

/* Thread-safe snapshots for UI and rtx_task */
void sat_tracker_getSnapshot(sat_track_snap_t *out);
void sat_tracker_getRfTarget(sat_rf_target_t *out);

/* Resolve active observer coordinates (latched GPS -> last GPS -> manual QTH) */
void sat_tracker_resolveObs(const gps_t *gps, sat_obs_t *obsOut, bool *usingGpsOut);

/* Force immediate latch of current GPS fix (called on manual '*' refresh) */
void sat_tracker_syncGpsNow(const gps_t *gps);

#ifdef __cplusplus
}
#endif

#endif /* SAT_TRACKER_H */
