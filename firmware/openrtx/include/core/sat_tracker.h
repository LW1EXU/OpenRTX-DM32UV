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

/* Where the observer position comes from */
typedef enum {
    SAT_OBS_GPS = 0,    /* GPS with a fix */
    SAT_OBS_LAST_GPS,   /* Last position given by the GPS */
    SAT_OBS_MANUAL      /* Locator set by the user */
} sat_obs_src_t;

typedef struct {
    bool       active;
    uint8_t    satIdx;
    char       name[SAT_NAME_LEN];
    uint8_t    flags;
    sat_obs_src_t obsSrc;
    int16_t    tleAgeDays;  /* Age of the orbital data, -1 if the time is not set */
    bool       canArm;      /* The repeater needs an arming tone (SO-50) */
    bool       arming;      /* txCtcssX10 is the arming tone, for one transmission */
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

/* Recompute a single list item (e.g. when one pass finishes LOS) */
void sat_tracker_refreshPassItem(const datetime_t *utcNow, const gps_t *gps,
                                 sat_list_item_t *item);

/* Start / stop live tracking (optional cachedPass avoids recomputing 48 h scan -> instant open) */
bool sat_tracker_start(size_t satIdx, const datetime_t *utcNow, const gps_t *gps);
bool sat_tracker_startWithPass(size_t satIdx, const sat_pass_t *cachedPass,
                               const datetime_t *utcNow, const gps_t *gps);
void sat_tracker_stop(void);
bool sat_tracker_isActive(void);

/* Recompute only the current elevation of a list item */
void sat_tracker_refreshLook(double nowJd, const gps_t *gps, sat_list_item_t *item);

/* Julian Date of a time read from the internal clock, corrected with the GPS time
 * when the clock is known to be wrong */
double sat_tracker_clockToJd(const datetime_t *rtc);

/* True if the clock (or the GPS) has a real date */
bool sat_tracker_isTimeValid(const datetime_t *rtc);

/* Age in days of the orbital data of a satellite, -1 if the time is not valid */
int16_t sat_tracker_tleAge(size_t satIdx, const datetime_t *rtc);

/* True while tracking, from leadSec seconds before the satellite rises until it sets */
bool sat_tracker_isPassNear(int32_t leadSec);

/* Switch the arming tone of the tracked satellite on or off. It goes off by itself
 * after one transmission. Returns false if the satellite does not have one. */
bool sat_tracker_toggleArm(void);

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

/* Source of the position given by sat_tracker_resolveObs() */
sat_obs_src_t sat_tracker_obsSource(const gps_t *gps);

/* Force immediate latch of current GPS fix (called on manual '*' refresh) */
void sat_tracker_syncGpsNow(const gps_t *gps);

#ifdef __cplusplus
}
#endif

#endif /* SAT_TRACKER_H */
