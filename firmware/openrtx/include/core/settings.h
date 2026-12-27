/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_H
#define SETTINGS_H

#include "hwconfig.h"
#include <stdbool.h>

typedef enum
{
    TIMER_OFF =  0,
    TIMER_5S  =  1,
    TIMER_10S =  2,
    TIMER_15S =  3,
    TIMER_20S =  4,
    TIMER_25S =  5,
    TIMER_30S =  6,
    TIMER_1M  =  7,
    TIMER_2M  =  8,
    TIMER_3M  =  9,
    TIMER_4M  = 10,
    TIMER_5M  = 11,
    TIMER_15M = 12,
    TIMER_30M = 13,
    TIMER_45M = 14,
    TIMER_1H  = 15
}
display_timer_t;

typedef struct
{
    uint8_t brightness;           // Display brightness
    uint8_t contrast;             // Display contrast
    uint8_t sqlLevel;             // Squelch level
    uint8_t voxLevel;             // Vox level
    int8_t  utc_timezone;         // Timezone, in units of half hours
    bool    gps_enabled;          // GPS active
    char    callsign[10];         // Plaintext callsign
    uint8_t display_timer   : 4,  // Standby timer
            m17_can         : 4;  // M17 CAN
    uint8_t vpLevel         : 3,  // Voice prompt level
            vpPhoneticSpell : 1,  // Phonetic spell enabled
            macroMenuLatch  : 1,  // Automatic latch of macro menu
            _reserved       : 3;
    bool    m17_can_rx;           // Check M17 CAN on RX
    char    m17_dest[10];         // M17 destination
    bool    showBatteryIcon;      // Battery display true: icon, false: percentage
    bool    gpsSetTime;           // Use GPS to ajust RTC time
    char    M17_meta_text[53];    // M17 Meta Text to send
    char    dstar_urcall[9];      // D-Star URCALL (default CQCQCQ)
    char    dstar_rpt1[9];        // D-Star RPT1 (blank = direct)
    char    dstar_rpt2[9];        // D-Star RPT2 (blank = direct)
    char    dstar_suffix[5];      // D-Star MY2 suffix (4 chars)
    char    dstar_msg[21];        // D-Star DV slow-data TX message
    uint8_t mic_gain;             // Mic ADC gain in dB (0..42, default 24)
    uint8_t display_dim;          // Standby dim brightness (0 = full off, 5..30)
    uint8_t m17_polarity    : 2,  // Reserved (kept for EEPROM compatibility)
            m17_rx_all      : 1,  // Reserved (kept for EEPROM compatibility)
            dual_watch      : 1,  // Dual Watch VFO A/B enabled
            rx_save         : 2,  // 0 = OFF, 1 = 1:2, 2 = 1:4
            aprs_en         : 1,  // APRS over FM enabled
            beep_en         : 1;  // Keypad / feedback beep enabled
    int8_t  m17_dev_trim;         // Reserved (kept for EEPROM compatibility)
    uint32_t aprs_freq;           // APRS FM frequency in Hz (default 144.930 MHz)
    uint8_t aprs_ssid;            // APRS SSID (0..15, default 7)
    uint8_t aprs_interval;        // APRS beacon interval index (0=manual, 1..6)
    char    aprs_comment[21];     // APRS beacon comment
    char    dstar_linked[9];      // Last linked D-Star reflector label
    char    m17_linked[10];       // Last linked M17 reflector label
    uint16_t aprs_tx_delay_ms;    // APRS AFSK TX preamble delay (0..1000 ms)
    uint8_t m17_tx_pol      : 1,  // Reserved (kept for EEPROM compatibility)
            m17_tx_engine   : 1,  // Reserved (kept for EEPROM compatibility)
            spk_vol_bar     : 1,  // Show digital DAC volume bar on S-Meter
            dstar_agc       : 1,  // D-Star MBE TX AGC + RX PLC optimization
            bcl_en          : 1,  // Busy Channel Lockout
            roger_beep      : 1,  // Roger beep tone on TX release
            aprs_smart      : 1,  // APRS SmartBeaconing (GPS speed/turn)
            _dm32_res       : 1;
    uint8_t spk_gain;             // Digital DAC speaker level (0..100, default 100)
    uint8_t tot_idx         : 3,  // TOT: 0=Off,1=30s,2=60s,3=120s,4=180s,5=300s
            am_rx_mode      : 2,  // AM RX: 0=Auto(108-136M), 1=FM, 2=AM
            dstar_standby   : 2,  // D-Star standby beep (dstar_standby_mode_t)
            _dm32_res2      : 1;
}
__attribute__((packed)) settings_t;


static const settings_t default_settings =
{
    100,                          // Brightness
#ifdef CONFIG_SCREEN_CONTRAST
    CONFIG_DEFAULT_CONTRAST,      // Contrast
#else
    255,                          // Contrast
#endif
    4,                            // Squelch level, 4 = S3
    0,                            // Vox level
    0,                            // UTC Timezone
    false,                        // GPS enabled
    "N0CALL",                     // Default callsign
    TIMER_30S,                    // 30 seconds
    0,                            // M17 CAN
    0,                            // Voice prompts off
    0,                            // Phonetic spell off
    1,                            // Automatic latch of macro menu enabled
    0,                            // not used
    false,                        // Check M17 CAN on RX
    "",                           // Empty M17 destination
    false,                        // Display battery icon
    false,                        // Update RTC with GPS
    "OpenRTX",                    // Default M17 meta text
    "CQCQCQ",                     // Default D-Star URCALL
    "",                           // Default D-Star RPT1 (direct)
    "",                           // Default D-Star RPT2 (direct)
    "DM32",                       // Default D-Star MY2 suffix
    "OpenRTX DM-32UV",            // Default D-Star TX message
    24,                           // Default Mic gain (24 dB)
    0,                            // Standby dim (0 = off)
    0,                            // M17 polarity: Auto
    1,                            // M17 RX all reflectors/groups
    0,                            // Dual Watch off by default
    0,                            // RX power save off by default
    0,                            // APRS off by default
    1,                            // Keypad beep on by default
    0,                            // M17 deviation trim 0%
    144930000u,                   // Default APRS frequency (144.930 MHz LU/R2)
    7,                            // APRS SSID -7 (handheld)
    0,                            // APRS manual beacon
    "OpenRTX DM-32UV",            // APRS comment
    "",                           // Last linked D-Star reflector
    "",                           // Last linked M17 reflector
    250u,                         // APRS TX delay 250 ms (0..1000 ms)
    0,                            // M17 TX polarity: Norm
    0,                            // M17 TX engine: FM-RAM wideband RRC
    1,                            // Digital speaker volume bar on by default (100% gain)
    1,                            // D-Star MBE TX AGC + RX PLC on
    0,                            // Busy Channel Lockout off
    0,                            // Roger beep off
    0,                            // APRS SmartBeaconing off
    0,                            // reserved
    100,                          // Digital DAC speaker level 100%
    4,                            // TOT default 180s (protects PA at 10W)
    0,                            // AM RX Auto (108-136 MHz Airband)
    0,                            // D-Star standby beep: alarm / high tone to me
    0,                            // reserved2
};

#endif /* SETTINGS_H */
