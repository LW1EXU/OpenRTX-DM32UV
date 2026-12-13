/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GPS driver header for the Baofeng DM-32UV (ATGM336H on UART1, PTB12 power).
 */
#ifndef GPS_DM32UV_H
#define GPS_DM32UV_H

#include "core/gps.h"

#ifdef __cplusplus
extern "C" {
#endif

const struct gpsDevice *gps_DM32UV_init(void);

#ifdef __cplusplus
}
#endif

#endif /* GPS_DM32UV_H */
