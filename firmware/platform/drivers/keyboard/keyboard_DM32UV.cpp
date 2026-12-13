/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Baofeng DM-32UV keypad and rotary encoder -- implements OpenRTX keyboard.h.
 *
 * Wiring and scan method from RadioFoundry's docs/spec/hardware-dm32.md
 * 3.9 and 6.1-6.3 (MIT), checked on a DM-32UV:
 *
 *  - A 5x4 matrix.  The rows are the LCD data lines DB0-DB4 (PTC7-11), so a
 *    scan takes them back from the i8080 controller as GPIOs, drives one row
 *    low at a time and reads the columns (PTB17-20, low = key closed).
 *  - SK1 and SK2 ground columns 3 and 4 on their own, with no row driven
 *    low: the columns are read once with every row high, and a column that
 *    is already low is a side key and is left out of the matrix scan.
 *  - The rotary encoder: A on PTB7, B on PTB6, both on the GPIO B bank
 *    interrupt (PIC source 14), every edge of either line.  The decoder
 *    rests where A == B; one detent is two steps.
 *
 * The scan runs in the UI thread, the same thread that renders, so it never
 * overlaps a display transfer; the display driver hands the bus back to the
 * controller before each render.
 */

extern "C" {
#include "interfaces/keyboard.h"
#include "interfaces/delays.h"
#include "peripherals/gpio.h"
}
#include "registers.h"
#include "pinmap.h"
#include <miosix.h>
#include <interfaces/interrupts.h>
#include <stdint.h>

#define COL_MASK (0xfu << KBD_COL_SHIFT)
#define COL_SK1 (1u << 2)    /* column 3, as a bit of the 4-bit column word */
#define COL_SK2 (1u << 3)    /* column 4 */

#define GPIOB_PIC_SOURCE 14u /* GPIO B bank interrupt (RF 6.3) */
/* GPIO register +0x78 selects both-edge interrupts per pin (RF 3.9);
 * registers.h names it ALT_FUNC_B after its use on the HD2. */
#define GPIO_INT_BOTHEDGE(port) ((port)->ALT_FUNC_B)

#define ENC_A_BIT (1u << 7)
#define ENC_B_BIT (1u << 6)
#define ENC_BITS (ENC_A_BIT | ENC_B_BIT)
#define ENC_STEPS_PER_DETENT 2
#define ENC_QUEUE_MAX 8 /* detents held for the UI; more are dropped */

/* Matrix (row, column) -> key (RF 6.1).  P1/P2, the left and right sides of
 * the 4-way key, are the arrows. */
static const keyboard_t keymap[KBD_ROW_COUNT][KBD_COL_COUNT] = {
    { KEY_ENTER, KEY_3, KEY_2, KEY_1 },     /* row 0: green */
    { KEY_LEFT, KEY_6, KEY_5, KEY_4 },      /* row 1: P1 */
    { KEY_RIGHT, KEY_9, KEY_8, KEY_7 },     /* row 2: P2 */
    { KEY_ESC, KEY_HASH, KEY_0, KEY_STAR }, /* row 3: red */
    { KEY_UP, KEY_DOWN, 0, 0 },             /* row 4 */
};

/* Encoder state, written by the interrupt only */
static uint8_t enc_state;            /* (A << 1) | B */
static int8_t enc_steps;             /* steps since the last rest state */
static volatile int32_t enc_detents; /* clockwise positive */

/* Encoder state, UI thread only */
static int32_t enc_taken;
static bool enc_reported;

/*
 * Every change of A or B is one step.  B changing into A != B, or A changing
 * into A == B, is a step clockwise (B leads A); the other two, counter-
 * clockwise (RF 6.3: direction -1 when A == B after a B edge).  A change of
 * both lines at once lost a step and counts as nothing.  A detent is counted
 * when the decoder comes back to rest (A == B) with two steps the same way;
 * a bounce returns to rest with fewer and is dropped.
 */
static void enc_sample(uint32_t port)
{
    uint8_t a = (port & ENC_A_BIT) ? 1 : 0;
    uint8_t b = (port & ENC_B_BIT) ? 1 : 0;
    uint8_t now = (uint8_t)((a << 1) | b);
    uint8_t changed = now ^ enc_state;
    enc_state = now;

    if (changed == 1)      /* B only */
        enc_steps += (a != b) ? 1 : -1;
    else if (changed == 2) /* A only */
        enc_steps += (a == b) ? 1 : -1;

    if (a == b) {
        if (enc_steps >= ENC_STEPS_PER_DETENT)
            enc_detents = enc_detents + 1;
        else if (enc_steps <= -ENC_STEPS_PER_DETENT)
            enc_detents = enc_detents - 1;
        enc_steps = 0;
    }
}

static void gpiob_isr(void *)
{
    uint32_t pending = GPIOB->INTSTATUS;
    GPIOB->PORTA_EOI = pending; /* ack before reading: a new edge re-raises */
    if (pending & ENC_BITS)
        enc_sample(GPIOB->EXT_PORT);
}

/* Columns as a 4-bit word, bit set = column low (key closed) */
static inline uint32_t read_columns(void)
{
    return (~GPIOB->EXT_PORT & COL_MASK) >> KBD_COL_SHIFT;
}

void kbd_init()
{
    for (uint8_t col = 0; col < KBD_COL_COUNT; ++col)
        gpio_setMode(KBD_COL(col), INPUT);

    /* DB5 and DB6 also turn into GPIOs during a scan: DB5 idles high, DB6
     * low, as the radio's own firmware leaves them (RF 5.1). Switch IO_DIPLEX2
     * before driving the pads so there is no pad conflict with the LCD bus. */
    SOCSYS->IO_DIPLEX2 = DM32_DIPLEX2_KEYS;
    gpio_setPin(LCD_DB5);
    gpio_setMode(LCD_DB5, OUTPUT);
    gpio_clearPin(LCD_DB6);
    gpio_setMode(LCD_DB6, OUTPUT);
    SOCSYS->IO_DIPLEX2 = DM32_DIPLEX2_LCD;

    gpio_setMode(ENC_A, INPUT);
    gpio_setMode(ENC_B, INPUT);

    miosix::GlobalIrqLock lock;
    enc_state = (uint8_t)((((GPIOB->EXT_PORT & ENC_A_BIT) ? 1 : 0) << 1)
                          | ((GPIOB->EXT_PORT & ENC_B_BIT) ? 1 : 0));
    enc_steps = 0;
    enc_detents = 0;
    enc_taken = 0;
    enc_reported = false;

    /* Edge interrupts on both edges of A and B, nothing else on the bank */
    GPIOB->INTEN &= ~ENC_BITS;
    GPIOB->INTTYPE_LEVEL |= ENC_BITS;
    GPIO_INT_BOTHEDGE(GPIOB) |= ENC_BITS;
    GPIOB->INTMASK &= ~ENC_BITS;
    GPIOB->PORTA_EOI = ENC_BITS;
    GPIOB->INTEN |= ENC_BITS;
    miosix::IRQregisterIrq(lock, GPIOB_PIC_SOURCE, gpiob_isr, nullptr);
}

void kbd_terminate()
{
    miosix::GlobalIrqLock lock;
    GPIOB->INTEN &= ~ENC_BITS;
    miosix::IRQunregisterIrq(lock, GPIOB_PIC_SOURCE, gpiob_isr, nullptr);
}

static keyboard_t scan_matrix(void)
{
    keyboard_t keys = 0;

    /* Take DB0-DB6 back as GPIOs before driving row levels (avoids LCD pad conflict) */
    SOCSYS->IO_DIPLEX2 = DM32_DIPLEX2_KEYS;
    for (unsigned row = 0; row < KBD_ROW_COUNT; ++row) {
        gpio_setPin(KBD_ROW(row));
        gpio_setMode(KBD_ROW(row), OUTPUT);
    }
    delayUs(5);

    /* Side keys, with every row high: a column already low is SK1 or SK2 */
    uint32_t idle = read_columns();
    if (idle & COL_SK1)
        keys |= KEY_MONI;
    if (idle & COL_SK2)
        keys |= KEY_F1;

    uint32_t rowCols[KBD_ROW_COUNT];
    for (unsigned row = 0; row < KBD_ROW_COUNT; ++row) {
        gpio_clearPin(KBD_ROW(row));
        delayUs(5);
        rowCols[row] = read_columns();
        gpio_setPin(KBD_ROW(row));
    }

    /* Re-read idle columns after all rows return high: prevents a side key
     * pressed mid-scan from ghosting as a matrix key (e.g. SK1 -> KEY_0). */
    delayUs(5);
    uint32_t idleAfter = read_columns();
    uint32_t sideMask = idle | idleAfter;
    if (idleAfter & COL_SK1)
        keys |= KEY_MONI;
    if (idleAfter & COL_SK2)
        keys |= KEY_F1;

    for (unsigned row = 0; row < KBD_ROW_COUNT; ++row) {
        uint32_t cols = rowCols[row] & ~sideMask;
        for (unsigned col = 0; col < KBD_COL_COUNT; ++col)
            if (cols & (1u << col))
                keys |= keymap[row][col];
    }

    SOCSYS->IO_DIPLEX2 = DM32_DIPLEX2_LCD; /* hand the bus back */
    return keys;
}

/*
 * The core sees a key only when the returned word changes, so one detent is
 * reported per call and the call after it reports none: up to 20 detents a
 * second at the UI's 40 Hz, with a few queued when the knob turns faster.
 */
static keyboard_t encoder_step(void)
{
    if (enc_reported) {
        enc_reported = false;
        return 0;
    }

    int32_t pending = enc_detents - enc_taken;
    if (pending > ENC_QUEUE_MAX) {
        enc_taken = enc_detents - ENC_QUEUE_MAX;
        pending = ENC_QUEUE_MAX;
    } else if (pending < -ENC_QUEUE_MAX) {
        enc_taken = enc_detents + ENC_QUEUE_MAX;
        pending = -ENC_QUEUE_MAX;
    }

    if (pending == 0)
        return 0;

    enc_reported = true;
    if (pending > 0) {
        enc_taken++;
        return KNOB_RIGHT;
    }

    enc_taken--;
    return KNOB_LEFT;
}

/*
 * RF 6.3 saw the bank interrupt stop being served on one radio (PIC source
 * 14 masked, cause unknown) while the bank kept requesting it.  An edge the
 * handler serves is acked within microseconds, so encoder bits still pending
 * at a scan mean the handler is not running: serve the bank here and unmask
 * the source again.
 */
static uint32_t enc_stalls;

static void encoder_watch(void)
{
    miosix::GlobalIrqLock lock;
    if ((GPIOB->INTSTATUS & ENC_BITS) == 0)
        return;

    enc_stalls++;
    gpiob_isr(nullptr);
    miosix::IRQregisterIrq(lock, GPIOB_PIC_SOURCE, gpiob_isr, nullptr);
}

keyboard_t kbd_getKeys()
{
    encoder_watch();
    return scan_matrix() | encoder_step();
}
