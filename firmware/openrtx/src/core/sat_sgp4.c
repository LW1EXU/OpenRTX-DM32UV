/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Clean-room SGP4 orbital propagator (WGS-72 constants from Spacetrack #3),
 * GMST / ECEF / Topocentric look angles, Doppler solver, and pass predictor.
 */
#include "core/sat_sgp4.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define TWOPI     (2.0 * M_PI)
#define DEG2RAD   (M_PI / 180.0)
#define RAD2DEG   (180.0 / M_PI)
#define MIN_PER_DAY 1440.0
#define SEC_PER_DAY 86400.0
#define C_LIGHT_MS  299792458.0

/* WGS-72 / Spacetrack #3 constants */
#define XKMPER    6378.135
#define XKE       0.0743669161331734132   /* sqrt(GM) in er^(3/2)/min */
#define CK2       5.413080e-4             /* 0.5 * J2 * a_E^2 */
#define CK4       6.2098875e-7            /* -0.375 * J4 * a_E^4 */
#define QOMS2T    1.88027915901527064e-9  /* ((120 - 78)/XKMPER)^4 */
#define S_PARAM   1.0122292801892716      /* 1 + 78/XKMPER */
#define A3OVK2    (0.004690139440023055)  /* -J3 / CK2 = -(-2.53881e-6) / 5.413080e-4 */
#define EARTH_F   (1.0 / 298.26)          /* WGS-72 flattening */
#define OMEGA_E   7.29211510e-5           /* Earth rotation rate rad/s */

static double fmod2p(double x)
{
    double r = fmod(x, TWOPI);
    if (r < 0.0)
        r += TWOPI;
    return r;
}

double sat_ymd_to_jd(int year, int month, int day, int hour, int min, double sec)
{
    if (month <= 2) {
        year -= 1;
        month += 12;
    }
    int A = year / 100;
    int B = 2 - A + (A / 4);
    double jd0 = floor(365.25 * (year + 4716))
               + floor(30.6001 * (month + 1))
               + day + B - 1524.5;
    double frac = ((double)hour + ((double)min + sec / 60.0) / 60.0) / 24.0;
    return jd0 + frac;
}

double sat_datetime_to_jd(const datetime_t *dt)
{
    if (dt == NULL)
        return 2461041.5; /* 2026-01-01 00:00:00 UTC fallback */
    int year = (dt->year < 100) ? (2000 + (int)dt->year) : (int)dt->year;
    int mon  = (dt->month >= 1 && dt->month <= 12) ? (int)dt->month : 1;
    int day  = (dt->date  >= 1 && dt->date  <= 31) ? (int)dt->date  : 1;
    return sat_ymd_to_jd(year, mon, day, dt->hour, dt->minute, (double)dt->second);
}

void sat_jd_to_datetime(double jd, datetime_t *out)
{
    if (out == NULL)
        return;
    memset(out, 0, sizeof(*out));
    /* Round to the second first, so that 23:59:59.9 rolls over to the next day,
     * month and year */
    int64_t sec = (int64_t)floor((jd + 0.5) * 86400.0 + 0.5);
    long z = (long)(sec / 86400);
    long secDay = (long)(sec % 86400);
    long a = z;
    if (z >= 2299161L) {
        long alpha = (long)floor(((double)z - 1867216.25) / 36524.25);
        a = z + 1L + alpha - (alpha / 4L);
    }
    long b = a + 1524L;
    long c = (long)floor(((double)b - 122.1) / 365.25);
    long d = (long)floor(365.25 * (double)c);
    long e = (long)floor((double)(b - d) / 30.6001);

    long day = b - d - (long)floor(30.6001 * (double)e);
    long mon = (e < 14L) ? (e - 1L) : (e - 13L);
    long yr  = (mon > 2L) ? (c - 4716L) : (c - 4715L);

    out->year   = (uint8_t)((yr >= 2000L && yr <= 2099L) ? (yr - 2000L) : 0L);
    out->month  = (int8_t)mon;
    out->date   = (int8_t)day;
    out->hour   = (int8_t)(secDay / 3600L);
    out->minute = (int8_t)((secDay % 3600L) / 60L);
    out->second = (int8_t)(secDay % 60L);
}

double sat_epoch_to_jd(uint16_t epochYear, double epochDay)
{
    int yr = (epochYear < 100u) ? ((epochYear >= 57u) ? (1900 + epochYear) : (2000 + epochYear))
                                : (int)epochYear;
    /* Jan 0.0 of yr + epochDay */
    double jdJan0 = sat_ymd_to_jd(yr, 1, 0, 0, 0, 0.0);
    return jdJan0 + epochDay;
}

bool sat_sgp4_init(sat_sgp4_t *st, const sat_keps_t *keps)
{
    if (st == NULL || keps == NULL)
        return false;
    memset(st, 0, sizeof(*st));

    if (keps->meanMotion <= 0.1 || keps->ecc < 0.0 || keps->ecc >= 0.999)
        return false;

    st->epochJd = sat_epoch_to_jd(keps->epochYear, keps->epochDay);
    st->xincl   = keps->inclDeg * DEG2RAD;
    st->xnodeo  = fmod2p(keps->raanDeg * DEG2RAD);
    st->eo      = keps->ecc;
    st->omegao  = fmod2p(keps->argpDeg * DEG2RAD);
    st->xmo     = fmod2p(keps->meanAnomDeg * DEG2RAD);
    st->xno     = keps->meanMotion * TWOPI / MIN_PER_DAY;
    st->bstar   = keps->bstar;

    /* Recover original mean motion (xnodp) and semimajor axis (aodp) */
    double a1 = pow(XKE / st->xno, 2.0 / 3.0);
    st->cosio = cos(st->xincl);
    st->sinio = sin(st->xincl);
    double theta2 = st->cosio * st->cosio;
    st->x3thm1 = 3.0 * theta2 - 1.0;
    double eosq = st->eo * st->eo;
    double betao2 = 1.0 - eosq;
    double betao = sqrt(betao2);
    double del1 = 1.5 * CK2 * st->x3thm1 / (a1 * a1 * betao * betao2);
    double ao = a1 * (1.0 - del1 * (0.5 * (2.0 / 3.0) + del1 * (1.0 + (134.0 / 81.0) * del1)));
    double delo = 1.5 * CK2 * st->x3thm1 / (ao * ao * betao * betao2);
    st->xnodp = st->xno / (1.0 + delo);
    st->aodp  = ao / (1.0 - delo);

    if (st->aodp <= 1.0)
        return false;

    /* Perigee height determines atmospheric drag parameters */
    double perigeeKm = (st->aodp * (1.0 - st->eo) - 1.0) * XKMPER;
    st->simple = (perigeeKm < 220.0);

    double s4 = S_PARAM;
    double qoms24 = QOMS2T;
    if (perigeeKm < 156.0) {
        s4 = (perigeeKm < 98.0) ? 20.0 : (perigeeKm - 78.0);
        double tmp = (120.0 - s4) / XKMPER;
        qoms24 = tmp * tmp * tmp * tmp;
        s4 = s4 / XKMPER + 1.0;
    }

    double pinvsq = 1.0 / (st->aodp * st->aodp * betao2 * betao2);
    double tsi = 1.0 / (st->aodp - s4);
    st->eta = st->aodp * st->eo * tsi;
    double etasq = st->eta * st->eta;
    double eeta = st->eo * st->eta;
    double psisq = fabs(1.0 - etasq);
    double coef = qoms24 * pow(tsi, 4.0);
    double coef1 = coef / pow(psisq, 3.5);
    double c2 = coef1 * st->xnodp * (st->aodp * (1.0 + 1.5 * etasq + eeta * (4.0 + etasq))
                + 0.75 * CK2 * tsi / psisq * st->x3thm1 * (8.0 + 3.0 * etasq * (8.0 + etasq)));
    st->c1 = st->bstar * c2;
    double c3 = (st->eo > 1.0e-4)
              ? (coef * tsi * A3OVK2 * st->xnodp * st->sinio / st->eo)
              : 0.0;
    st->x1mth2 = 1.0 - theta2;
    st->c4 = 2.0 * st->xnodp * coef1 * st->aodp * betao2 *
             (st->eta * (2.0 + 0.5 * etasq) + st->eo * (0.5 + 2.0 * etasq)
              - 2.0 * CK2 * tsi / (st->aodp * psisq) *
                (-3.0 * st->x3thm1 * (1.0 - 2.0 * eeta + etasq * (1.5 - 0.5 * eeta))
                 + 0.75 * st->x1mth2 * (2.0 * etasq - eeta * (1.0 + etasq))
                   * cos(2.0 * st->omegao)));
    st->c5 = 2.0 * coef1 * st->aodp * betao2 * (1.0 + 2.75 * (etasq + eeta) + eeta * etasq);

    double theta4 = theta2 * theta2;
    double temp1 = 3.0 * CK2 * pinvsq * st->xnodp;
    double temp2 = temp1 * CK2 * pinvsq;
    double temp3 = 1.25 * CK4 * pinvsq * pinvsq * st->xnodp;
    st->xmdot  = st->xnodp + 0.5 * temp1 * betao * st->x3thm1
               + 0.0625 * temp2 * betao * (13.0 - 78.0 * theta2 + 137.0 * theta4);
    double x1m5th = 1.0 - 5.0 * theta2;
    st->omgdot = -0.5 * temp1 * x1m5th
               + 0.0625 * temp2 * (7.0 - 114.0 * theta2 + 395.0 * theta4)
               + temp3 * (3.0 - 36.0 * theta2 + 49.0 * theta4);
    double xhdot1 = -temp1 * st->cosio;
    st->xnodot = xhdot1 + (0.5 * temp2 * (4.0 - 19.0 * theta2)
               + 2.0 * temp3 * (3.0 - 7.0 * theta2)) * st->cosio;
    st->omgcof = st->bstar * c3 * cos(st->omegao);
    st->xmcof  = (st->eo > 1.0e-4) ? (-(2.0 / 3.0) * coef * st->bstar / eeta) : 0.0;
    st->xnodcf = 3.5 * betao2 * xhdot1 * st->c1;
    st->t2cof  = 1.5 * st->c1;

    /* Guard polar-orbit singularity when cosio ~ -1 */
    double denom = 1.0 + st->cosio;
    if (fabs(denom) < 1.5e-12)
        denom = 1.5e-12;
    st->xlcof  = 0.125 * A3OVK2 * st->sinio * (3.0 + 5.0 * st->cosio) / denom;
    st->aycof  = 0.25 * A3OVK2 * st->sinio;
    st->delmo  = pow(1.0 + st->eta * cos(st->xmo), 3.0);
    st->sinmo  = sin(st->xmo);
    st->x7thm1 = 7.0 * theta2 - 1.0;

    if (!st->simple) {
        double c1sq = st->c1 * st->c1;
        st->d2 = 4.0 * st->aodp * tsi * c1sq;
        double temp = st->d2 * tsi * st->c1 / 3.0;
        st->d3 = (17.0 * st->aodp + s4) * temp;
        st->d4 = 0.5 * temp * st->aodp * tsi * (221.0 * st->aodp + 31.0 * s4) * st->c1;
        st->t3cof = st->d2 + 2.0 * c1sq;
        st->t4cof = 0.25 * (3.0 * st->d3 + st->c1 * (12.0 * st->d2 + 10.0 * c1sq));
        st->t5cof = 0.2 * (3.0 * st->d4 + 12.0 * st->c1 * st->d3
                    + 6.0 * st->d2 * st->d2 + 15.0 * c1sq * (2.0 * st->d2 + c1sq));
    }

    st->valid = true;
    return true;
}

/* Compute Greenwich Mean Sidereal Time (radians) from Julian Date */
static double gmst_rad(double jd)
{
    double tu = (jd - 2451545.0) / 36525.0;
    double gmstSec = 67310.54841
                   + (876600.0 * 3600.0 + 8640184.812866) * tu
                   + 0.093104 * tu * tu
                   - 6.2e-6 * tu * tu * tu;
    double rad = fmod(gmstSec * TWOPI / SEC_PER_DAY, TWOPI);
    if (rad < 0.0)
        rad += TWOPI;
    return rad;
}

/* Propagate SGP4 to ECI position (km) and velocity (km/s) */
static bool sgp4_eci(const sat_sgp4_t *st, double tsinceMin,
                     double rEci[3], double vEci[3])
{
    if (!st->valid || fabs(tsinceMin) > (365.0 * MIN_PER_DAY))
        return false;

    double xmdf   = st->xmo + st->xmdot * tsinceMin;
    double omgadf = st->omegao + st->omgdot * tsinceMin;
    double xnoddf = st->xnodeo + st->xnodot * tsinceMin;
    double omega  = omgadf;
    double xmp    = xmdf;
    double tsq    = tsinceMin * tsinceMin;
    double xnode  = xnoddf + st->xnodcf * tsq;
    double tempa  = 1.0 - st->c1 * tsinceMin;
    double tempe  = st->bstar * st->c4 * tsinceMin;
    double templ  = st->t2cof * tsq;

    if (!st->simple) {
        double delomg = st->omgcof * tsinceMin;
        double u_mo   = 1.0 + st->eta * cos(xmdf);
        double delm   = st->xmcof * (u_mo * u_mo * u_mo - st->delmo);
        double temp   = delomg + delm;
        xmp   = xmdf + temp;
        omega = omgadf - temp;
        double tcube = tsq * tsinceMin;
        double tfour = tsinceMin * tcube;
        tempa = tempa - st->d2 * tsq - st->d3 * tcube - st->d4 * tfour;
        tempe = tempe + st->bstar * st->c5 * (sin(xmp) - st->sinmo);
        templ = templ + st->t3cof * tcube + tfour * (st->t4cof + tsinceMin * st->t5cof);
    }

    double a = st->aodp * tempa * tempa;
    double e = st->eo - tempe;
    if (a <= 0.9 || a > 100.0 || !isfinite(a) || !isfinite(e))
        return false;
    if (e < 1.0e-6) e = 1.0e-6;
    if (e >= 1.0)   return false;
    double xl = xmp + omega + xnode + st->xnodp * templ;
    double beta = sqrt(1.0 - e * e);
    double sqrtA = sqrt(a);
    double xn = XKE / (a * sqrtA);

    /* Long-period periodics */
    double axn = e * cos(omega);
    double temp = 1.0 / (a * beta * beta);
    double xll = temp * st->xlcof * axn;
    double aynl = temp * st->aycof;
    double xlt = xl + xll;
    double ayn = e * sin(omega) + aynl;

    /* Solve Kepler's equation for (E + omega) via Newton-Raphson */
    double capu = fmod2p(xlt - xnode);
    double epw = capu;
    double sinepw = 0.0, cosepw = 1.0, ecose = 0.0, esine = 0.0;
    for (int iter = 0; iter < 10; ++iter) {
        sinepw = sin(epw);
        cosepw = cos(epw);
        ecose = axn * cosepw + ayn * sinepw;
        esine = axn * sinepw - ayn * cosepw;
        double f = capu - epw + esine;
        if (fabs(f) < 1.0e-12)
            break;
        double df = 1.0 - ecose;
        double delta = f / df;
        if (delta > 0.95) delta = 0.95;
        else if (delta < -0.95) delta = -0.95;
        epw += delta;
    }

    /* Short-period preliminary quantities */
    double elsq = axn * axn + ayn * ayn;
    double pl = a * (1.0 - elsq);
    if (pl < 0.0)
        return false;
    double r = a * (1.0 - ecose);
    double invR = 1.0 / r;
    double rdot = XKE * sqrtA * esine * invR;
    double rfdot = XKE * sqrt(pl) * invR;
    double betall = sqrt(1.0 - elsq);
    double temp2 = a * invR;
    double esine_factor = esine / (1.0 + betall);
    double cosu = temp2 * (cosepw - axn + ayn * esine_factor);
    double sinu = temp2 * (sinepw - ayn - axn * esine_factor);
    double u = atan2(sinu, cosu);
    double sin2u = 2.0 * sinu * cosu;
    double cos2u = 2.0 * cosu * cosu - 1.0;

    /* Short-period periodics */
    double invPl = 1.0 / pl;
    double ck2InvPl = CK2 * invPl;
    double ck2InvPl2 = ck2InvPl * invPl;
    double rk = r * (1.0 - 1.5 * ck2InvPl2 * betall * st->x3thm1)
              + 0.5 * ck2InvPl * st->x1mth2 * cos2u;
    double uk = u - 0.25 * ck2InvPl2 * st->x7thm1 * sin2u;
    double xnodek = xnode + 1.5 * ck2InvPl2 * st->cosio * sin2u;
    double xinck  = st->xincl + 1.5 * ck2InvPl2 * st->cosio * st->sinio * cos2u;
    double rdotk  = rdot - xn * ck2InvPl * st->x1mth2 * sin2u;
    double rfdotk = rfdot + xn * ck2InvPl * (st->x1mth2 * cos2u + 1.5 * st->x3thm1);

    /* Orientation vectors */
    double sinuk = sin(uk), cosuk = cos(uk);
    double sinik = sin(xinck), cosik = cos(xinck);
    double sinnok = sin(xnodek), cosnok = cos(xnodek);
    double xmx = -sinnok * cosik;
    double xmy =  cosnok * cosik;
    double ux = xmx * sinuk + cosnok * cosuk;
    double uy = xmy * sinuk + sinnok * cosuk;
    double uz = sinik * sinuk;
    double vx = xmx * cosuk - cosnok * sinuk;
    double vy = xmy * cosuk - sinnok * sinuk;
    double vz = sinik * cosuk;

    /* Convert from Earth radii & er/min to km and km/s */
    const double vScale = XKMPER / 60.0;
    rEci[0] = rk * ux * XKMPER;
    rEci[1] = rk * uy * XKMPER;
    rEci[2] = rk * uz * XKMPER;
    vEci[0] = (rdotk * ux + rfdotk * vx) * vScale;
    vEci[1] = (rdotk * uy + rfdotk * vy) * vScale;
    vEci[2] = (rdotk * uz + rfdotk * vz) * vScale;
    return true;
}

bool sat_sgp4_look(const sat_sgp4_t *st, double jd, const sat_obs_t *obs, sat_look_t *out)
{
    if (st == NULL || obs == NULL || out == NULL || !st->valid)
        return false;
    memset(out, 0, sizeof(*out));

    double tsinceMin = (jd - st->epochJd) * MIN_PER_DAY;
    double rEci[3], vEci[3];
    if (!sgp4_eci(st, tsinceMin, rEci, vEci))
        return false;

    /* Observer geodetic -> ECI at GMST */
    double lat = obs->latDeg * DEG2RAD;
    double lon = obs->lonDeg * DEG2RAD;
    double theta = fmod2p(gmst_rad(jd) + lon);
    double sinLat = sin(lat), cosLat = cos(lat);
    double sinTh  = sin(theta), cosTh = cos(theta);

    double c = 1.0 / sqrt(1.0 + EARTH_F * (EARTH_F - 2.0) * sinLat * sinLat);
    double s = (1.0 - EARTH_F) * (1.0 - EARTH_F) * c;
    double achcp = (XKMPER * c + obs->altKm) * cosLat;

    double oEci[3] = {
        achcp * cosTh,
        achcp * sinTh,
        (XKMPER * s + obs->altKm) * sinLat
    };
    double ovEci[3] = {
        -OMEGA_E * oEci[1],
         OMEGA_E * oEci[0],
         0.0
    };

    double rx = rEci[0] - oEci[0];
    double ry = rEci[1] - oEci[1];
    double rz = rEci[2] - oEci[2];
    double vx = vEci[0] - ovEci[0];
    double vy = vEci[1] - ovEci[1];
    double vz = vEci[2] - ovEci[2];

    double rangeKm = sqrt(rx * rx + ry * ry + rz * rz);
    if (rangeKm < 1.0)
        return false;

    /* Rotate relative vector into topocentric South-East-Up (SEZ) frame */
    double topS =  sinLat * cosTh * rx + sinLat * sinTh * ry - cosLat * rz;
    double topE = -sinTh * rx          + cosTh * ry;
    double topZ =  cosLat * cosTh * rx + cosLat * sinTh * ry + sinLat * rz;

    double az = atan2(-topE, topS) + M_PI;
    if (az < 0.0)     az += TWOPI;
    if (az >= TWOPI)  az -= TWOPI;
    double el = asin(fmax(-1.0, fmin(1.0, topZ / rangeKm)));
    double rangeRateKmS = (rx * vx + ry * vy + rz * vz) / rangeKm;

    out->azDeg       = az * RAD2DEG;
    out->elDeg       = el * RAD2DEG;
    out->rangeKm     = rangeKm;
    out->rangeRateMs = rangeRateKmS * 1000.0;
    out->valid       = true;
    return true;
}

uint32_t sat_doppler_rx(uint32_t nominalDlHz, double rangeRateMs)
{
    if (nominalDlHz == 0u)
        return 0u;
    double f = (double)nominalDlHz * (1.0 - rangeRateMs / C_LIGHT_MS);
    return (f > 0.0) ? (uint32_t)(f + 0.5) : 0u;
}

uint32_t sat_doppler_tx(uint32_t nominalUlHz, double rangeRateMs)
{
    if (nominalUlHz == 0u)
        return 0u;
    double f = (double)nominalUlHz * (1.0 + rangeRateMs / C_LIGHT_MS);
    return (f > 0.0) ? (uint32_t)(f + 0.5) : 0u;
}

/* Precomputed observer geodetic constants for fast pass scanning */
typedef struct {
    double latRad;
    double lonRad;
    double sinLat;
    double cosLat;
    double achcp;
    double oZ;
} obs_cache_t;

static void obs_cache_init(obs_cache_t *oc, const sat_obs_t *obs)
{
    oc->latRad = obs->latDeg * DEG2RAD;
    oc->lonRad = obs->lonDeg * DEG2RAD;
    oc->sinLat = sin(oc->latRad);
    oc->cosLat = cos(oc->latRad);
    double c = 1.0 / sqrt(1.0 + EARTH_F * (EARTH_F - 2.0) * oc->sinLat * oc->sinLat);
    double s = (1.0 - EARTH_F) * (1.0 - EARTH_F) * c;
    oc->achcp = (XKMPER * c + obs->altKm) * oc->cosLat;
    oc->oZ    = (XKMPER * s + obs->altKm) * oc->sinLat;
}

/* Fast sin(elevation) evaluator for pass scanning: skips velocity, atan2, asin,
 * and redundant observer trig (~4-6x faster on soft-float C-SKY, exact horizon sign). */
static bool sgp4_sin_el_fast(const sat_sgp4_t *st, double jd,
                             const obs_cache_t *oc, double *sinElOut)
{
    double tsinceMin = (jd - st->epochJd) * MIN_PER_DAY;
    if (!st->valid || fabs(tsinceMin) > (365.0 * MIN_PER_DAY))
        return false;

    double xmdf   = st->xmo + st->xmdot * tsinceMin;
    double omgadf = st->omegao + st->omgdot * tsinceMin;
    double xnoddf = st->xnodeo + st->xnodot * tsinceMin;
    double omega  = omgadf;
    double xmp    = xmdf;
    double tsq    = tsinceMin * tsinceMin;
    double xnode  = xnoddf + st->xnodcf * tsq;
    double tempa  = 1.0 - st->c1 * tsinceMin;
    double tempe  = st->bstar * st->c4 * tsinceMin;
    double templ  = st->t2cof * tsq;

    if (!st->simple) {
        double delomg = st->omgcof * tsinceMin;
        double u_mo   = 1.0 + st->eta * cos(xmdf);
        double delm   = st->xmcof * (u_mo * u_mo * u_mo - st->delmo);
        double temp   = delomg + delm;
        xmp   = xmdf + temp;
        omega = omgadf - temp;
        double tcube = tsq * tsinceMin;
        double tfour = tsinceMin * tcube;
        tempa = tempa - st->d2 * tsq - st->d3 * tcube - st->d4 * tfour;
        tempe = tempe + st->bstar * st->c5 * (sin(xmp) - st->sinmo);
        templ = templ + st->t3cof * tcube + tfour * (st->t4cof + tsinceMin * st->t5cof);
    }

    double a = st->aodp * tempa * tempa;
    double e = st->eo - tempe;
    if (a <= 0.9 || a > 100.0 || !isfinite(a) || !isfinite(e))
        return false;
    if (e < 1.0e-6) e = 1.0e-6;
    if (e >= 1.0)   return false;

    double xl = xmp + omega + xnode + st->xnodp * templ;
    double axn = e * cos(omega);
    double temp = 1.0 / (a * (1.0 - e * e));
    double xlt = xl + temp * st->xlcof * axn;
    double ayn = e * sin(omega) + temp * st->aycof;

    double capu = fmod2p(xlt - xnode);
    double epw = capu;
    double sinepw = 0.0, cosepw = 1.0, ecose = 0.0, esine = 0.0;
    for (int iter = 0; iter < 6; ++iter) {
        sinepw = sin(epw);
        cosepw = cos(epw);
        ecose = axn * cosepw + ayn * sinepw;
        esine = axn * sinepw - ayn * cosepw;
        double f = capu - epw + esine;
        if (fabs(f) < 1.0e-7)
            break;
        double delta = f / (1.0 - ecose);
        if (delta > 0.95) delta = 0.95;
        else if (delta < -0.95) delta = -0.95;
        epw += delta;
    }

    double elsq = axn * axn + ayn * ayn;
    double pl = a * (1.0 - elsq);
    if (pl < 0.0)
        return false;
    double r = a * (1.0 - ecose);
    double invR = 1.0 / r;
    double betall = sqrt(1.0 - elsq);
    double temp2 = a * invR;
    double esf = esine / (1.0 + betall);
    double cosu = temp2 * (cosepw - axn + ayn * esf);
    double sinu = temp2 * (sinepw - ayn - axn * esf);
    double sin2u = 2.0 * sinu * cosu;
    double cos2u = 2.0 * cosu * cosu - 1.0;

    double invPl = 1.0 / pl;
    double ck2InvPl = CK2 * invPl;
    double ck2InvPl2 = ck2InvPl * invPl;
    double rk = r * (1.0 - 1.5 * ck2InvPl2 * betall * st->x3thm1)
              + 0.5 * ck2InvPl * st->x1mth2 * cos2u;
    /* Small-angle perturbation on (sinu, cosu) avoids atan2+sin+cos! */
    double duk = -0.25 * ck2InvPl2 * st->x7thm1 * sin2u;
    double sinuk = sinu + cosu * duk;
    double cosuk = cosu - sinu * duk;
    double xnodek = xnode + 1.5 * ck2InvPl2 * st->cosio * sin2u;
    double xinck  = st->xincl + 1.5 * ck2InvPl2 * st->cosio * st->sinio * cos2u;

    double sinik = sin(xinck), cosik = cos(xinck);
    double sinnok = sin(xnodek), cosnok = cos(xnodek);
    double xmx = -sinnok * cosik;
    double xmy =  cosnok * cosik;
    double rkKm = rk * XKMPER;
    double rEciX = rkKm * (xmx * sinuk + cosnok * cosuk);
    double rEciY = rkKm * (xmy * sinuk + sinnok * cosuk);
    double rEciZ = rkKm * (sinik * sinuk);

    double theta = fmod2p(gmst_rad(jd) + oc->lonRad);
    double sinTh = sin(theta), cosTh = cos(theta);
    double rx = rEciX - oc->achcp * cosTh;
    double ry = rEciY - oc->achcp * sinTh;
    double rz = rEciZ - oc->oZ;
    double rangeSq = rx * rx + ry * ry + rz * rz;
    if (rangeSq < 1.0)
        return false;

    double topZ = oc->cosLat * (cosTh * rx + sinTh * ry) + oc->sinLat * rz;
    *sinElOut = topZ / sqrt(rangeSq);
    return true;
}

static double bisect_horizon_fast(const sat_sgp4_t *st, const obs_cache_t *oc,
                                  double jdLo, double jdHi, bool rising)
{
    for (int i = 0; i < 12; ++i) {
        double mid = 0.5 * (jdLo + jdHi);
        double se = -1.0;
        if (!sgp4_sin_el_fast(st, mid, oc, &se))
            break;
        bool above = (se >= 0.0);
        if (above == rising)
            jdHi = mid;
        else
            jdLo = mid;
    }
    return 0.5 * (jdLo + jdHi);
}

bool sat_predict_next_pass(const sat_sgp4_t *st, const sat_obs_t *obs,
                           double startJd, double minElDeg, double maxHours,
                           sat_pass_t *out)
{
    if (st == NULL || obs == NULL || out == NULL || !st->valid)
        return false;
    memset(out, 0, sizeof(*out));

    obs_cache_t oc;
    obs_cache_init(&oc, obs);
    double minSinEl = sin(minElDeg * DEG2RAD);

    const double fineStepDays = 25.0 / SEC_PER_DAY; /* 25 s above-horizon step */
    const double backStepDays = 30.0 / SEC_PER_DAY; /* 30 s backward AOS search */
    const double endJd = startJd + (maxHours / 24.0);

    double curSinEl = -1.0;
    if (!sgp4_sin_el_fast(st, startJd, &oc, &curSinEl))
        return false;

    double t = startJd;
    bool prevAbove = (curSinEl >= 0.0);

    /* If currently above horizon, walk backwards to recover true AOS (handles LEO & MEO) */
    double curAos = startJd;
    if (prevAbove) {
        double tb = startJd;
        for (int b = 0; b < 240; ++b) {
            double tbPrev = tb - backStepDays;
            double se = 0.0;
            if (!sgp4_sin_el_fast(st, tbPrev, &oc, &se))
                break;
            if (se < 0.0) {
                curAos = bisect_horizon_fast(st, &oc, tbPrev, tb, true);
                break;
            }
            tb = tbPrev;
        }
    }

    double lastSinEl = curSinEl;
    while (t < endJd) {
        if (!prevAbove) {
            /* Mathematically safe adaptive step below horizon (never skips passes >= 5 deg):
             * sin(-30 deg) = -0.50 -> 180 s; sin(-14.5 deg) = -0.25 -> 90 s; near horizon -> 45 s */
            double dt;
            if (lastSinEl < -0.50)
                dt = 180.0 / SEC_PER_DAY;
            else if (lastSinEl < -0.25)
                dt = 90.0 / SEC_PER_DAY;
            else
                dt = 45.0 / SEC_PER_DAY;

            double tNext = t + dt;
            double nxtSinEl = -1.0;
            if (!sgp4_sin_el_fast(st, tNext, &oc, &nxtSinEl))
                return false;
            lastSinEl = nxtSinEl;
            if (nxtSinEl >= 0.0) {
                curAos = bisect_horizon_fast(st, &oc, t, tNext, true);
                prevAbove = true;
            } else {
                t = tNext;
                continue;
            }
        }

        /* Scan entire pass from true curAos in 25 s steps to get exact peak & LOS */
        double maxSinEl = -1.0;
        double tcaJd = curAos;
        double losJd = curAos;
        bool foundLos = false;
        double ts = curAos + fineStepDays;

        for (int step = 0; step < 300 && ts <= endJd + 0.1; ++step) {
            double se = -1.0;
            if (!sgp4_sin_el_fast(st, ts, &oc, &se))
                break;
            if (se > maxSinEl) {
                maxSinEl = se;
                tcaJd = ts;
            }
            if (se < 0.0) {
                losJd = bisect_horizon_fast(st, &oc, ts - fineStepDays, ts, false);
                foundLos = true;
                break;
            }
            ts += fineStepDays;
        }

        if (!foundLos)
            losJd = ts;

        /* Refine TCA around peak (+/- 20 s in 5 s steps) */
        for (int d = -4; d <= 4; ++d) {
            if (d == 0) continue;
            double td = tcaJd + ((double)d * 5.0) / SEC_PER_DAY;
            if (td < curAos || td > losJd)
                continue;
            double se = -1.0;
            if (sgp4_sin_el_fast(st, td, &oc, &se) && se > maxSinEl) {
                maxSinEl = se;
                tcaJd = td;
            }
        }

        /* ... and to the second: overhead passes move one degree per second */
        double peak = tcaJd;
        for (int d = -4; d <= 4; ++d) {
            double td = peak + (double)d / SEC_PER_DAY;
            double se = -1.0;
            if (d == 0 || td < curAos || td > losJd)
                continue;
            if (sgp4_sin_el_fast(st, td, &oc, &se) && se > maxSinEl) {
                maxSinEl = se;
                tcaJd = td;
            }
        }

        if (maxSinEl >= minSinEl && losJd > startJd) {
            out->found      = true;
            out->inProgress = (curAos <= startJd && losJd >= startJd);
            out->aosJd      = curAos;
            out->tcaJd      = tcaJd;
            out->losJd      = losJd;
            out->maxElDeg   = asin(fmax(-1.0, fmin(1.0, maxSinEl))) * RAD2DEG;

            /* Sample sky-track arc from AOS to LOS for polar radar display. The points
             * get closer near the highest one, where the azimuth changes faster:
             * otherwise the live dot would not run on the line. */
            out->arcCount = 0u;
            const int half = (int)(SAT_ARC_POINTS / 2u);
            for (int k = -half; k <= half; ++k) {
                double u = (double)k / (double)half;
                double t0 = (k < 0) ? (tcaJd - (tcaJd - curAos) * u * u)
                                    : (tcaJd + (losJd - tcaJd) * u * u);
                sat_look_t lk;
                if (sat_sgp4_look(st, t0, obs, &lk)) {
                    out->arc[out->arcCount].azDeg = (int16_t)(lk.azDeg + 0.5);
                    int elI = (int)(lk.elDeg + (lk.elDeg >= 0.0 ? 0.5 : -0.5));
                    if (elI < 0) elI = 0;
                    if (elI > 90) elI = 90;
                    out->arc[out->arcCount].elDeg = (int8_t)elI;
                    out->arcCount++;
                }
            }
            return true;
        }

        /* Continue searching strictly past this rejected pass's LOS */
        t = losJd + fineStepDays;
        prevAbove = false;
        lastSinEl = -0.02;
    }

    return false;
}
