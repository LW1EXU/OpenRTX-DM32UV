# Estado Actual del Proyecto — OpenRTX Baofeng DM-32UV

**Última actualización:** 2026-12-13  
**Versión flasheada en el handy:** **v4** (`openrtx_dm32uv.bin`, `305 120 B`, `SHA-256: 4b3f37cbed70aa10...`, `75/75` sectores verificados)  
**Firmware en el handy ahora (2026-12-13 14:39):** build de diagnóstico `diag-afcap v2` (`sha256 ecaa4ece…`) = v4 + volcado AF de APRS por UART0. Volver a build normal en el paso A1 del plan v5.  
**Plan propuesto:** [`docs/PLAN_V5.md`](PLAN_V5.md) (pendiente de aprobación).  
**Plan ejecutado:** [`docs/PLAN_V4.md`](PLAN_V4.md) (Bloque A + Bloque B + C1 AM Banda Aérea completados y flasheados; C2 RDA5807M WFM pendiente para v5)

---

## 0. Plan v6 (estabilidad) — en curso

Fase 0A (revisión completa del código): hallazgos en `docs/REVISION_V6.md`. Ya
aplicados en el código (sin flashear): RX D-Star/M17 "pegado" al cambiar de modo
o con dual watch (R3); cola de eventos de UI con carrera y una tecla por vuelta
(U3, U4); el volcado diag congelaba UI y radio (D1). El equipo todavía tiene la
diag v5 (SHA `97843261…`).

## 1. Presupuesto de recursos (medido en v4)

| Recurso | Valor actual | Límite | Margen |
|---|---|---|---|
| Flash de programa (`>= 0xC000`) | **305 120 B** (~298 KB) | ~976 KB | ~678 KB libres |
| Heap Miosix libre al arranque (QEMU) | **93 112 B** / 98 168 B | 288 KB RAM total | Holgado |
| Stack `rtx_thread` (`THREAD_PRIO_RT=3`) | **8 192 B** | — | Buffers DSP/FEC fuera del stack |
| Stack `ui_thread` (`THREAD_PRIO_NORMAL=1`) | **3 072 B** | — | — |
| Stack `codecThread` (`THREAD_PRIO_HIGH=2`) | **16 384 B** | — | — |
| EEPROM emulada (`0xFE0000–0xFEFFFF`) | **198 B** (`6 B` hdr + `192 B` `settings_t`) | 254 B/registro | **56 B libres** (`_Static_assert`) |

---

## 2. Matriz de estado funcional (Hardware real + QEMU + Unit tests)

| Subsistemas / Función | Estado actual | Notas técnicas / Campo |
|---|---|---|
| Arranque, LCD 240×320 RGB565, teclado, perilla, EEPROM | **OK (Hardware + QEMU v4)** | `pad_conflict=0`, guarda VFO A/B y ajustes en `0xFE0000–0xFEFFFF`. |
| Estabilidad RTOS y apagado con perilla | **OK (v3+v4)** | Deadlock `AUDIO_CONTROL`/`hd2mic_sync`, race `codec_stop`/`pthread_join`, stack `rtx_thread` 8 KB, mutex `audio_path`, timeouts FM-RAM/FIFO, filtro BREAK UART0 en PTT, apagado *lock-free*. |
| FM RX / TX, Squelch, CTCSS/DCS, Monitor, DTMF, Dual Watch | **OK + ampliado en v4** | **9 niveles calibrados de potencia:** `50 mW, 100 mW, 250 mW, 500 mW, 1 W, 2.5 W, 5 W, 8 W, 10 W` (`Macro 6` y `Settings → Radio → Power`) + lectura `PA DAC` en `Menu → Info`. |
| TOT + BCL + Key/Roger/Alert Beep | **LISTO EN v4 (QEMU OK, falta campo)** | TOT (`Off/30/60/120/180/300 s`, default `180 s`) y BCL en FM/M17/D-Star con banner rojo + tono de alerta 600 Hz; Key Beep y Roger Beep por FIFO de 16 muestras. |
| D-Star RX / TX (AMBE-2400 MBE punto fijo) + Reflectores | **TX OK en campo (bt50 en RF-A, 2026-12-13). RX: cola anti-jitter + sin recorte, FALTA CAMPO** | TX: pulso GMSK bt50 en RF-A y RF-B. RX: hilo reproductor con 60 ms de colchón (antes el parlante repetía 20 ms viejos ante tramas tardías), `RX_HEADROOM` 9 dB + makeup +6 dB con limitador suave, filtro de presencia [-1,10,-1]/8. AGC TX Q8 + PLC RX + `RPT1`/`RPT2` col. 8 + `DSTAR_FLAG_REPEATER` + preámbulo 120 ms. |
| M17 TX / RX (`SoftDemod8k` + `SoftViterbi` + FIFO 16) | **TX OK / RX mejorado** | Motores `FM-RAM` y `HW 4FSK`, polaridad TX/RX independiente, `bw_fm_25k`, soft Viterbi `uint32_t`. |
| APRS TX: motor **FM-RAM** (por defecto) o **DDS** (`Menu → APRS → TX Engine`) | **FM-RAM nuevo, FALTA CAMPO (A/B contra DDS)** | FM-RAM: AFSK por software de fase continua, ±3,0 kHz, FD6818 en modo DMR (banco `tools/banco-aprs/banco_tx.c`). DDS (FD6818 Tone1 `0x70`/`0x71`, ganancia 66, desviación sin medir): sin zumbido, 1200 baud exactos, `TX Delay` ampliado de `0..500 ms` a **`0..1000 ms`** (`nrziBuf[640]`, 5120 bits), SmartBeaconing automático en `threads.c`. |
| **APRS RX (Decodificador Bell 202 en FM)** | **FUNCIONA con señal fuerte (prueba 2026-12-13: 18 paquetes/3 min, Last Heard OK); margen chico con señal débil/twist alto y pérdidas de muestras intermitentes → Plan v5 Bloque A** | En FM con APRS activo, FD6818 pasa a `FD6818_MODE_DMR` (ruta I/Q probada de M17/D-Star) → `HR_C7000 RF_ADC` → `MODEM_FM_RX_AUDIO` plano 8 kHz (`FM_BANDWIDTH=0x00`), audio parlante por DAC interno (`SPK_SOURCE=0`, `AUDIO_CONTROL_FM_PLAY`), `rxSleep` bloqueado durante APRS, nivel en vivo `L:<afLvl>` en `Menu → APRS`. |
| GPS (`ATGM336H`, UART1, `PTB12` active-low) | **LISTO EN v4 (Maidenhead + SmartBeacon)** | Lee NMEA, fija RTC, muestra **Grid Maidenhead 6 caracteres** (`GF05tj`) en `Menu → GPS` y dispara SmartBeaconing APRS. |
| AM Banda Aérea (108–136 MHz, RX-only) | **LISTO EN v4 (QEMU OK, falta campo)** | `CONFIG_AM_RX=1` activo en `fd6818` (AGC 42 pasos, `FD6818_BW_AM=0x0048`), `vhf_minFreq=108`, badge `AM AIR [RX]`, `Settings → Radio → AM Airband` (`Auto/FM/AM`), TX bloqueado por hardware fuera de bandas de aficionado. |
| Radio FM Comercial (`RDA5807M`, 65–108 MHz) | **Pendiente (futuro v5)** | Chip presente en `PTA25`/`PTA26`; reservado para siguiente iteración tras validar v4 en campo. |

---

## 3. Mapa rápido de archivos clave (`firmware/` en monorepo `OpenRTX-DM32UV`)

- **Baseband / RF:**
  - `platform/drivers/baseband/radio_DM32UV.cpp` — Implementación `radio.h` (FM, M17, D-Star, APRS TX FM-RAM y DDS, potencia PA, RX sleep, squelch).
  - `platform/drivers/baseband/hrc7000_dm32.cpp` — Baseband HR_C7000, codec interno, captura AF 8 kHz (`SYS_INTERP_FM_RX`) y modulador FM-RAM TX (`SYS_INTERP_FM_TX`).
  - `platform/drivers/baseband/fd6818/fd6818.c` & `.h` — Transceptor FD6818/FD6818B (incluye `CONFIG_AM_RX` y Tone1 DDS).
  - `platform/drivers/baseband/Modulator_HRC7000.cpp` & `Demodulator_HRC7000.cpp` — Enlace M17 TX/RX.
- **Audio y RTOS:**
  - `platform/drivers/audio/audio_DM32UV.cpp` — Enrutamiento `AMP_EN`, `SPK_SOURCE`, `MIC_PATH`.
  - `platform/drivers/audio/inputStream_HD2.cpp` — Captura micrófono 8 kHz (`HD2_IRQ_PCM_CAP`, timeout 100 ms).
  - `platform/drivers/audio/outputStream_DM32UV.cpp` — Salida parlante por `MODEM_PROMPT_FIFO` (bloques de 16 muestras).
  - `openrtx/src/core/audio_codec.c`, `audio_path.cpp`, `threads.c`, `openrtx/include/core/threads.h`.
- **Protocolos y Modos:**
  - `openrtx/src/rtx/rtx.cpp`, `OpMode_FM.cpp`, `OpMode_M17.cpp`, `OpMode_DSTAR.cpp`.
  - `openrtx/src/protocols/APRS/aprs.c` & `openrtx/include/protocols/APRS/aprs.h`.
  - `openrtx/include/protocols/M17/SoftDemod8k.hpp`, `Viterbi.hpp`, `FrameDecoder.hpp/.cpp`.
  - `openrtx/src/core/reflectors.c` & `openrtx/include/core/reflectors.h`.
- **Plataforma, Calibración y UI:**
  - `platform/targets/DM-32UV/platform.c`, `pinmap.h`, `hwconfig.h`, `hwconfig.c`.
  - `platform/drivers/NVM/nvmem_DM32UV.c`, `baofeng_cal.c` & `.h`.
  - `platform/drivers/GPS/gps_DM32UV.c` & `.h`.
  - `openrtx/include/core/settings.h`, `openrtx/src/ui/default/ui.c`, `ui_main.c`, `ui_menu.c`.
  - `tests/unit/dm32uv_dsp_test.cpp` (suite de pruebas unitarias DM-32UV).
