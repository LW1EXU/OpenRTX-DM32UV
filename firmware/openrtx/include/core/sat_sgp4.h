/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room SGP4 orbital propagator, topocentric look-angle calculator,
 * exact Doppler shift solver, and 24-hour pass predictor for amateur
 * satellites (based on public-domain Spacetrack Report #3 / WGS-72 constants).
 */
#ifndef SAT_SGP4_H
#define SAT_SGP4_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datetime.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SAT_ARC_POINTS 13u

typedef struct {
    uint16_t epochYear;   /* Full year, e.g. 2026 */
    double   epochDay;    /* Fractional day of year (1.0 .. 366.999999) */
    double   inclDeg;     /* Inclination, degrees */
    double   raanDeg;     /* Right Ascension of Ascending Node, degrees */
    double   ecc;         /* Eccentricity (0 .. < 1) */
    double   argpDeg;     /* Argument of Perigee, degrees */
    double   meanAnomDeg; /* Mean Anomaly, degrees */
    double   meanMotion;  /* Revolutions per day */
    double   bstar;       /* Drag term (1 / Earth radii) */
} sat_keps_t;

typedef struct {
    double epochJd;
    double xincl;
    double xnodeo;
    double eo;
    double omegao;
    double xmo;
    double xno;       /* rad / min */
    double bstar;
    double aodp;
    double xnodp;
    double xmdot;
    double omgdot;
    double xnodot;
    double omgcof;
    double xmcof;
    double xnodcf;
    double t2cof;
    double t3cof;
    double t4cof;
    double t5cof;
    double c1;
    double c4;
    double c5;
    double d2, d3, d4;
    double delmo;
    double sinmo;
    double eta;
    double xlcof;
    double aycof;
    double x3thm1;
    double x1mth2;
    double x7thm1;
    double cosio;
    double sinio;
    bool   simple;
    bool   valid;
} sat_sgp4_t;

typedef struct {
    double latDeg;  /* Observer geodetic latitude, degrees (-90..+90) */
    double lonDeg;  /* Observer longitude, degrees (-180..+180) */
    double altKm;   /* Observer altitude above MSL, km */
} sat_obs_t;

typedef struct {
    double azDeg;        /* Azimuth, 0..360 deg (0=N, 90=E, 180=S, 270=W) */
    double elDeg;        /* Elevation, -90..+90 deg */
    double rangeKm;      /* Slant range, km */
    double rangeRateMs;  /* Radial velocity, m/s (<0 approaching, >0 receding) */
    bool   valid;
} sat_look_t;

typedef struct {
    int16_t azDeg;
    int8_t  elDeg;
} sat_arc_pt_t;

typedef struct {
    bool         found;
    bool         inProgress;
    double       aosJd;
    double       tcaJd;
    double       losJd;
    double       maxElDeg;
    sat_arc_pt_t arc[SAT_ARC_POINTS];
    uint8_t      arcCount;
} sat_pass_t;

/* Convert OpenRTX UTC datetime_t (year = 0..99 -> 2000..2099) to Julian Date */
double sat_datetime_to_jd(const datetime_t *dt);

/* Convert Julian Date back to UTC datetime_t */
void sat_jd_to_datetime(double jd, datetime_t *out);

/* Convert calendar UTC (full year, month 1..12, day 1..31, h, m, s) to Julian Date */
double sat_ymd_to_jd(int year, int month, int day, int hour, int min, double sec);

/* Convert TLE epoch (full year + fractional day of year) to Julian Date */
double sat_epoch_to_jd(uint16_t epochYear, double epochDay);

/* Initialize SGP4 element cache from Keplerian elements */
bool sat_sgp4_init(sat_sgp4_t *st, const sat_keps_t *keps);

/* Propagate to Julian Date jd and compute topocentric Az/El/Range/RangeRate */
bool sat_sgp4_look(const sat_sgp4_t *st, double jd, const sat_obs_t *obs, sat_look_t *out);

/* Exact relativistic/classical first-order Doppler frequency shift (Hz) */
uint32_t sat_doppler_rx(uint32_t nominalDlHz, double rangeRateMs);
uint32_t sat_doppler_tx(uint32_t nominalUlHz, double rangeRateMs);

/* Predict next pass above minElDeg within maxHours (e.g. 24.0 h) from startJd */
bool sat_predict_next_pass(const sat_sgp4_t *st, const sat_obs_t *obs,
                           double startJd, double minElDeg, double maxHours,
                           sat_pass_t *out);

#ifdef __cplusplus
}
#endif

#endif /* SAT_SGP4_H */
