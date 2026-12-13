/*
 * SPDX-FileCopyrightText: Copyright 2026 The RadioFoundry Authors
 * SPDX-License-Identifier: MIT
 *
 * Minimal read-only flash descriptor for baofeng_cal.c on OpenRTX DM-32UV.
 */
#ifndef HAL_FLASH_H
#define HAL_FLASH_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t size;
    bool (*read)(uint32_t addr, void *buf, uint32_t len);
} hal_flash_t;

#endif /* HAL_FLASH_H */
