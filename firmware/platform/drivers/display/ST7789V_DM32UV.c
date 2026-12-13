/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ST7789-class display driver for the Baofeng DM-32UV: 240x320 portrait,
 * RGB565, on the HR_C7000 hardware i8080 controller @0x12000000.  A write to
 * INDEX (+0x00) sends one command byte, a write to DATA (+0x04) one data byte.
 *
 * Panel facts (reset timing, init sequence, MADCTL 0xC0, inversion on, the
 * controller set-up and the gap after each byte) are from RadioFoundry's
 * docs/spec/hardware-dm32.md 3.10 and 7 (MIT), measured on a DM-32UV.
 *
 * The LCD data lines DB0-DB4 are also the keypad rows: the keypad driver
 * takes them as GPIOs during a scan and hands them back.  Both run in the UI
 * thread, so a scan never interleaves with a render.
 *
 * OpenRTX's graphics layer owns the RGB565 framebuffer and pushes it here.
 */

#include "interfaces/display.h"
#include "interfaces/delays.h"
#include "hwconfig.h"
#include "registers.h"
#include "pinmap.h"
#include "peripherals/gpio.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "drivers/backlight/backlight.h"

#define LCD_CFG_VALUE 0x303u /* controller configuration (RF 3.10) */

/*
 * The core redraws the whole frame on every status update (10 times a
 * second), and a full frame is 150 KB over a byte-wide bus.  A hash of each
 * row's pixels as last sent lets a render skip the rows that did not change;
 * hashing a row in RAM costs far less than sending it.
 */
static uint32_t row_hash[CONFIG_SCREEN_HEIGHT];
static bool row_hash_valid;

enum {
    ST7789_SLPOUT = 0x11,
    ST7789_INVON = 0x21,
    ST7789_DISPON = 0x29,
    ST7789_CASET = 0x2a,
    ST7789_RASET = 0x2b,
    ST7789_RAMWR = 0x2c,
    ST7789_TEON = 0x35,
    ST7789_MADCTL = 0x36,
};

/* The controller needs a few cycles after each byte (RF 3.10) */
static inline void byte_gap(void)
{
    for (volatile uint32_t i = 0; i < 4; i = i + 1) {
    }
}

static inline void send_cmd(uint8_t cmd)
{
    LCD_HW->INDEX = cmd;
    byte_gap();
}

static inline void send_data(uint8_t d)
{
    LCD_HW->DATA = d;
    byte_gap();
}

static void send_seq(uint8_t cmd, const uint8_t *data, size_t len)
{
    send_cmd(cmd);
    for (size_t i = 0; i < len; i++)
        send_data(data[i]);
}

static void set_window(uint16_t x0, uint16_t x1, uint16_t y0, uint16_t y1)
{
    const uint8_t cols[4] = { x0 >> 8, x0 & 0xff, x1 >> 8, x1 & 0xff };
    const uint8_t rows[4] = { y0 >> 8, y0 & 0xff, y1 >> 8, y1 & 0xff };
    send_seq(ST7789_CASET, cols, sizeof(cols));
    send_seq(ST7789_RASET, rows, sizeof(rows));
}

/* Init sequence after sleep out (RF 7), as { cmd, length, data... } */
static const uint8_t init_seq[] = {
    0xb2,          5,    0x0c, 0x0c, 0x00, 0x33, 0x33, /* porch control */
    ST7789_TEON,   1,    0x00,       /* tearing effect line on */
    ST7789_MADCTL, 1,    0xc0,       /* MY, MX: portrait, turned 180 */
    0x3a,          1,    0x05,       /* 16 bits per pixel */
    0xb7,          1,    0x56,       /* gate control */
    0xbb,          1,    0x17,       /* VCOM */
    0xc0,          1,    0x2c,       /* LCM control */
    0xc2,          1,    0x01,       /* VDV/VRH from command */
    0xc3,          1,    0x0b,       /* VRH */
    0xc6,          1,    0xef,       /* frame rate, normal mode */
    0xd0,          1,    0xa7,       /* power control 1, short form */
    0xd0,          2,    0xa4, 0xa1, /* power control 1 */
    0xd6,          1,    0xa1, 0xe0, 14,   0x70, 0x03, 0x08, 0x07, 0x08,
    0x15,          0x30, 0x54, 0x47, 0x3a, 0x15, 0x14, 0x2b, 0x2e, /* positive gamma */
    0xe1,          14,   0x70, 0x06, 0x0a, 0x09, 0x06, 0x03, 0x2f, 0x44,
    0x47,          0x38, 0x12, 0x15, 0x29, 0x2f, /* negative gamma */
};

void display_init(void)
{
    /* Bus pins to the i8080 controller; reset and RD as GPIO outputs, both
     * high.  The whole-register pad-mux value is in pinmap.h. */
    SOCSYS->IO_DIPLEX2 = DM32_DIPLEX2_LCD;
    gpio_setMode(LCD_RD, OUTPUT);
    gpio_setPin(LCD_RD);
    gpio_setMode(LCD_RST, OUTPUT);
    gpio_setPin(LCD_RST);

    LCD_HW->WCFG = LCD_CFG_VALUE;
    LCD_HW->EN |= 1u;
    for (uint32_t n = 100000; n != 0 && (LCD_HW->EN & 2u) == 0; n--) {
    }

    /* Reset: high, 120 ms, low, 120 ms, high, 120 ms (RF 7) */
    delayMs(120);
    gpio_clearPin(LCD_RST);
    delayMs(120);
    gpio_setPin(LCD_RST);
    delayMs(120);

    send_cmd(ST7789_SLPOUT);
    delayMs(120);

    for (size_t i = 0; i < sizeof(init_seq); i += 2 + init_seq[i + 1])
        send_seq(init_seq[i], &init_seq[i + 2], init_seq[i + 1]);

    send_cmd(ST7789_INVON); /* the panel needs inversion for normal colors */

    /* Clear the frame memory to black */
    set_window(0, CONFIG_SCREEN_WIDTH - 1, 0, CONFIG_SCREEN_HEIGHT - 1);
    send_cmd(ST7789_RAMWR);
    for (size_t i = 0; i < (size_t)CONFIG_SCREEN_WIDTH * CONFIG_SCREEN_HEIGHT;
         ++i) {
        send_data(0);
        send_data(0);
    }

    send_cmd(ST7789_DISPON);
    row_hash_valid = false; /* the next render sends every row */

    backlight_init();       /* the core sets the level (openrtx.c) */
}

void display_terminate(void)
{
    /* Framebuffer is owned by the graphics layer; nothing to free. */
}

static uint32_t hash_row(const uint16_t *p)
{
    uint32_t h = 2166136261u; /* FNV-1a */
    for (size_t x = 0; x < CONFIG_SCREEN_WIDTH; ++x) {
        h = (h ^ p[x]) * 16777619u;
    }
    return h;
}

static void send_rows(uint16_t startRow, uint16_t endRow, const uint16_t *fb)
{
    set_window(0, CONFIG_SCREEN_WIDTH - 1, startRow, endRow - 1);
    send_cmd(ST7789_RAMWR);

    const uint16_t *p = fb + (size_t)startRow * CONFIG_SCREEN_WIDTH;
    const size_t n = (size_t)(endRow - startRow) * CONFIG_SCREEN_WIDTH;

    /* Big-endian RGB565, one byte per DATA write */
    for (size_t i = 0; i < n; ++i) {
        uint16_t v = p[i];
        send_data(v >> 8);
        send_data(v & 0xffu);
    }
}

static void render_rows(uint16_t startRow, uint16_t endRow, const void *fb)
{
    if (endRow > CONFIG_SCREEN_HEIGHT)
        endRow = CONFIG_SCREEN_HEIGHT;
    if (startRow >= endRow)
        return;

    /* The keypad scan may have left the shared pins as GPIOs */
    SOCSYS->IO_DIPLEX2 = DM32_DIPLEX2_LCD;

    const uint16_t *pix = (const uint16_t *)fb;
    uint16_t runStart = 0;
    bool inRun = false;

    /* Send each run of changed rows with one window */
    for (uint16_t y = startRow; y < endRow; ++y) {
        uint32_t h = hash_row(pix + (size_t)y * CONFIG_SCREEN_WIDTH);
        bool changed = !row_hash_valid || (h != row_hash[y]);
        row_hash[y] = h;

        if (changed && !inRun) {
            runStart = y;
            inRun = true;
        } else if (!changed && inRun) {
            send_rows(runStart, y, pix);
            inRun = false;
        }
    }

    if (inRun)
        send_rows(runStart, endRow, pix);

    if (startRow == 0 && endRow == CONFIG_SCREEN_HEIGHT)
        row_hash_valid = true;
}

void display_renderRows(uint8_t startRow, uint8_t endRow, void *fb)
{
    /* The interface takes 8-bit rows: only the top 256 rows can be named */
    render_rows(startRow, endRow, fb);
}

void display_render(void *fb)
{
    render_rows(0, CONFIG_SCREEN_HEIGHT, fb);
}
