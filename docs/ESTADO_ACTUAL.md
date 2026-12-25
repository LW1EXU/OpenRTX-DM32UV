# Estado Actual del Proyecto — OpenRTX Baofeng DM-32UV

**Última actualización:** 2026-12-24  
**Versión actual en `main`:** **`v0.3.2`** (`openrtx-dm32uv-v0.3.2.bin`, `310 432 B`, `SHA-256: 1eba6ccd90c78262...`, verificada en Catch2 + C-SKY + QEMU, pendiente prueba en campo).  
**Versión de referencia confirmada en campo:** `v0.3.1` (`f03b289`, APRS DDS 32 + banco por cable).  
**Plan maestro aprobado:** `v0.3.2` (fixes base + `retuneFast`) → **`v0.4.0`** (reemplazo completo *clean-room* GPLv3 de D-Star inspirado en OpenDMR) → **`v0.5.0`** (trackeo completo de satélites con SGP4, Doppler, radar polar, script USB TLE/RTC y APRS satelital `ARISS`).

---

## 1. Presupuesto de recursos (medido en `v0.3.2`)

| Recurso | Valor actual | Límite | Margen |
|---|---|---|---|
| Flash de programa (`>= 0xC000`) | **310 432 B** (~303 KB) | ~976 KB | ~673 KB libres |
| Heap Miosix libre al arranque (QEMU) | **92 088 B** / 97 144 B | 288 KB RAM total | Holgado |
| Stack `rtx_thread` (`THREAD_PRIO_RT=3`) | **8 192 B** | — | Buffers DSP/FEC fuera del stack |
| Stack `ui_thread` (`THREAD_PRIO_NORMAL=1`) | **3 072 B** | — | — |
| Stack `codecThread` (`THREAD_PRIO_HIGH=2`) | **16 384 B** | — | — |
| EEPROM emulada (`0xFE0000–0xFE7FFF`) | **198 B** (`6 B` hdr + `192 B` `settings_t`) | 254 B/registro | **56 B libres** (`_Static_assert`) |
| Flash protegida libre (`0xFE8000–0xFEFFFF`) | **0 B** usados | 32 KB | Reservada para `SatStore` (`v0.5.0`) |

---

## 2. Matriz de estado funcional (Hardware real + QEMU + Unit tests)

| Subsistemas / Función | Estado actual | Notas técnicas / Campo |
|---|---|---|
| Arranque, LCD 240×320 RGB565, teclado, perilla, EEPROM | **OK (`v0.3.2`)** | `pad_conflict=0`, cola de eventos UI con mutex + fusión `EVENT_STATUS` + drenado 8 eventos/vuelta. |
| Estabilidad RTOS, `rxSleeping` y apagado con perilla | **OK (`v0.3.2`)** | `wakeFdIfSleeping()` corrige despertar del FD6818 en RX Save; `dstarOk`/`lsfOk` limpios al cambiar de modo; apagado *lock-free*. |
| FM RX / TX, Squelch, CTCSS/DCS, Monitor, DTMF, Dual Watch | **OK (`v0.3.2`)** | 9 niveles calibrados (`50 mW..10 W`), nuevo `radio_dm32uv_retuneFast()` sin cortes para Doppler. |
| TOT + BCL + Key/Roger/Alert Beep | **OK (QEMU / v0.3.1)** | TOT (`Off..300 s`, default `180 s`), BCL en FM/M17/D-Star, Key/Roger/Alert beep FIFO 16 muestras. |
| D-Star RX / TX | **A REEMPLAZAR EN `v0.4.0`** | Se eliminará por completo el stack anterior (`lyra XE1POC`) y se reescribirá *clean-room* GPLv3 con arquitectura nivel OpenDMR + vocoder desacoplado de `rtx_thread`. |
| M17 TX / RX (`SoftDemod8k` + `SoftViterbi` + FIFO 16) | **TX OK / RX mejorado** | Motores `FM-RAM` y `HW 4FSK`, polaridad TX/RX independiente, banco M17 reservado para `v0.6.0`. |
| APRS TX (FD6818 Tone1 DDS nivel 32) | **OK en campo (`v0.3.1`)** | 1200 baud exactos, `TX Delay` `0..1000 ms`, SmartBeaconing en `threads.c`, banco TX por cable. |
| APRS RX (Bell 202 I/Q en FM) | **Listo (falta campo)** | Ruta `FD6818_MODE_DMR` → `HR_C7000 RF_ADC` → discriminador plano 8 kHz + DAC interno + nivel `L:<afLvl>`. |
| GPS (`ATGM336H`, UART1, `PTB12` active-low) | **OK** | NMEA, RTC, Grid Maidenhead 6 caracteres (`GF05tj`), SmartBeaconing. |
| AM Banda Aérea (108–136 MHz, RX-only) | **OK (QEMU)** | `CONFIG_AM_RX=1`, AGC 42 pasos, badge `AM AIR [RX]`, TX bloqueado fuera de banda amateur. |
| Trackeo de Satélites (SGP4 + Doppler + UI OpenRTX) | **Planificado (`v0.5.0`)** | SGP4, lista de pases, radar polar Az/El, Doppler RX/TX en vivo + offset perilla, `SatStore` en `0xFE8000`, script USB TLEs/RTC, APRS satelital `ARISS`. |
| Radio FM Comercial (`RDA5807M`, 65–108 MHz) | **Backlog (`v0.6.x`)** | Chip presente en `PTA25`/`PTA26`. |

---

## 3. Mapa rápido de archivos clave (`firmware/` en monorepo `OpenRTX-DM32UV`)

- **Baseband / RF:**
  - `platform/drivers/baseband/radio_DM32UV.cpp` — Implementación `radio.h` (FM, M17, D-Star, APRS TX DDS, `wakeFdIfSleeping`, `radio_dm32uv_retuneFast`).
  - `platform/drivers/baseband/hrc7000_dm32.cpp` — Baseband HR_C7000, codec interno, captura AF 8 kHz (`SYS_INTERP_FM_RX`) y modulador FM-RAM TX (`SYS_INTERP_FM_TX`).
  - `platform/drivers/baseband/fd6818/fd6818.c` & `.h` — Transceptor FD6818/FD6818B (incluye `CONFIG_AM_RX`, Tone1 DDS y `fd6818_set_freq_live`).
  - `platform/drivers/baseband/Modulator_HRC7000.cpp` & `Demodulator_HRC7000.cpp` — Enlace M17 TX/RX.
- **Audio y RTOS:**
  - `platform/drivers/audio/audio_DM32UV.cpp`, `inputStream_HD2.cpp`, `outputStream_DM32UV.cpp`.
  - `openrtx/src/core/audio_codec.c`, `audio_path.cpp`, `threads.c`, `openrtx/include/core/threads.h`.
- **Protocolos y Modos:**
  - `openrtx/src/rtx/rtx.cpp`, `OpMode_FM.cpp`, `OpMode_M17.cpp`, `OpMode_DSTAR.cpp`.
  - `openrtx/src/protocols/APRS/aprs.c` & `.h`; `openrtx/src/protocols/DSTAR/` (a reemplazar en `v0.4.0`).
  - `openrtx/src/core/reflectors.c` & `.h`.
- **Plataforma, Calibración y UI:**
  - `platform/targets/DM-32UV/platform.c`, `pinmap.h`, `hwconfig.h`, `hwconfig.c`.
  - `platform/drivers/NVM/nvmem_DM32UV.c`, `baofeng_cal.c` & `.h`.
  - `platform/drivers/GPS/gps_DM32UV.c` & `.h`.
  - `openrtx/include/core/settings.h`, `openrtx/src/ui/default/ui.c`, `ui_main.c`, `ui_menu.c`.
  - `tests/unit/dm32uv_dsp_test.cpp`.
