# Estado Actual del Proyecto — OpenRTX Baofeng DM-32UV

**Última actualización:** 2026-12-27  
**Última versión estable, en `main` y en el handy:** **`v0.4.6`** (`openrtx-dm32uv-v0.4.6.bin`, `369 760 B`, `SHA-256: 3e4b671fb22b273c...`, 91 sectores verificados en 28 s).  
**Versión de referencia:** `v0.4.6`. LW1EXU usó las v0.3.2 a v0.4.6 en su radio y anduvieron (la v0.4.6, en D-Star).  
**Repositorio:** reorganizado el 2026-12-25 (guías nuevas, historial aparte, autoría unificada). El código del firmware no cambió.  
**Estrategia de versiones:** **`v0.4.0`** consolida el reemplazo completo *clean-room* GPLv3 de D-Star + modalidad completa de satélites (SGP4, Doppler, radar polar, USB TLE/RTC, ISS APRS); los ajustes de campo y mejoras puntuales salen como sub-updates **`v0.4.1`, `v0.4.2`, …**.

---

## 1. Presupuesto de recursos (medido en `v0.4.4`)

| Recurso | Valor actual | Límite | Margen |
|---|---|---|---|
| Flash de programa (`>= 0xC000`) | **365 608 B** (~357 KB) | ~976 KB | ~619 KB libres |
| Heap Miosix libre al arranque (QEMU) | **72 632 B** / 77 688 B | 288 KB RAM total | Holgado |
| Stack `rtx_thread` (`THREAD_PRIO_RT=3`) | **8 192 B** | — | Buffers DSP/FEC fuera del stack |
| Stack `ui_thread` (`THREAD_PRIO_NORMAL=1`) | **4 096 B** | — | Ampliado +1 KB para SGP4/UI |
| Stack `dstar_codec_worker` (`THREAD_PRIO_HIGH=2`) | **10 240 B** | — | Solo activo en llamada D-Star |
| Stack `codecThread` M17 (`THREAD_PRIO_HIGH=2`) | **16 384 B** | — | Solo activo en llamada M17 |
| EEPROM emulada (`0xFE0000–0xFE7FFF`) | **198 B** (`6 B` hdr + `192 B` `settings_t`) | 254 B/registro | **56 B libres** (`_Static_assert`) |
| Flash protegida Satélites (`0xFE8000–0xFEFFFF`) | **~3.4 KB** (`sat_blob_t`, 32 sats + QTH + CRC-16) | 32 KB | ~28.6 KB libres |

---

## 2. Matriz de estado funcional (Hardware real + QEMU + Unit tests)

| Subsistemas / Función | Estado actual | Notas técnicas / Campo |
|---|---|---|
| Menús en español, menú rápido y pantalla principal | **Sin publicar (falta campo)** | Primera parte de `v0.5.0`. 384 728 B, heap libre 71 608 B. Letras con acento en `UbuntuLatin1.h` (`tools/generar-glifos-latinos.py`), UTF-8 en `graphics.c`. `CONFIG_NO_CODEPLUG` esconde bancos, canales y contactos hasta que existan. Teclas `6` (escáner) y `#` (editar teclas) reservadas. |
| Arranque, LCD 240×320 RGB565, teclado, perilla, EEPROM | **OK (`v0.4.0`)** | `pad_conflict=0`, cola UI con mutex + fusión `EVENT_STATUS` + drenado 8 eventos/vuelta. |
| Estabilidad RTOS, `rxSleeping` y apagado con perilla | **OK (`v0.4.0`)** | `wakeFdIfSleeping()`, `dstarOk`/`lsfOk` limpios al cambiar de modo, apagado *lock-free*. |
| FM RX / TX, Squelch, CTCSS/DCS, Monitor, DTMF, Dual Watch | **OK (`v0.4.0`)** | 9 niveles calibrados (`50 mW..10 W`), `radio_dm32uv_retuneFast()` sin cortes para Doppler. |
| TOT + BCL + Key/Roger/Alert Beep | **OK (QEMU / v0.3.1)** | TOT (`Off..300 s`, default `180 s`), BCL en FM/M17/D-Star, beeps FIFO 16 muestras. |
| D-Star RX / TX (*clean-room* GPLv3) | **OK (`v0.4.6`)** | RF verificado 0.0% BER (ID-51a + WPSD, 1431/1431 RX limpias, `maxUs = 4.0 ms`). En `v0.4.4`: calibración 0 dB `logAmp`, voicing MBE armónico-vs-valle con histéresis, pitch anti-octava, hangover silencio 120 ms, HPF mic 79 Hz y AGC RMS. **`v0.4.5`:** codificador nuevo (PESQ 2,98 contra 2,16 en la PC), 369 792 B, stack del worker 12 288 B, máximo medido 8 ms por cuadro de 20 ms. **`v0.4.6`:** reglas del chip DVSI al codificar y decodificar (PESQ 3,00 al transmitir, 2,54 al recibir). |
| Satélites (SGP4 + Doppler + Radar polar + USB TLE/RTC) | **Revisado para `v0.5.0` (falta campo)** | Enclavamiento GPS anti-jitter + refresco automático de GPS/pases cada **25 min** (y manual con `*`), apertura/ESC 0 ms, `sgp4_sin_el_fast` (~10×), SGP4 calibrado al mm vs Vallado `#00005`. Coincide con la librería `sgp4` a 0,0002° y 2 m en los 9 satélites, sin pases perdidos. Reloj corregido con el GPS (`gps_getClockDelta()`), catálogo con migración, legible por versiones anteriores, `sat_tracker_tick()` fuera de `state_mutex`. |
| Batería | **Corregido (falta campo)** | `battery_updateGauge()`: descarta muestras al transmitir y 8 s después, histéresis de 2 %. |
| M17 TX / RX (`SoftDemod8k` + `SoftViterbi` + FIFO 16) | **TX OK / RX mejorado** | Helpers FFT MIT aislados en `codec2_fixed/` sin dependencia de D-Star; banco M17 reservado para futuro. |
| APRS TX (FD6818 Tone1 DDS nivel 32) | **OK en campo (`v0.3.1`)** | 1200 baud exactos, `TX Delay` `0..1000 ms`, SmartBeaconing, ruta `ARISS` en modo satélite. |
| APRS RX (Bell 202 I/Q en FM) | **Listo (falta campo)** | Ruta `FD6818_MODE_DMR` → `HR_C7000 RF_ADC` → discriminador plano 8 kHz + DAC interno. |
| GPS (`ATGM336H`, UART1, `PTB12` active-low) | **OK** | NMEA, RTC, Grid Maidenhead 6 caracteres (`GF05tj`), SmartBeaconing, QTH automático en Satélites. |
| AM Banda Aérea (108–136 MHz, RX-only) | **OK (QEMU)** | `CONFIG_AM_RX=1`, AGC 42 pasos, badge `AM AIR [RX]`, TX bloqueado fuera de banda amateur. |
| Radio FM Comercial (`RDA5807M`, 65–108 MHz) | **Backlog (`v0.5.x`)** | Chip presente en `PTA25`/`PTA26`. |

---

## 3. Mapa rápido de archivos clave (`firmware/` en monorepo `OpenRTX-DM32UV`)

- **Baseband / RF:**
  - `platform/drivers/baseband/radio_DM32UV.cpp` — Implementación `radio.h` (FM, M17, D-Star, APRS TX DDS, `wakeFdIfSleeping`, `radio_dm32uv_retuneFast`).
  - `platform/drivers/baseband/hrc7000_dm32.cpp` — Baseband HR_C7000, codec interno, captura AF 8 kHz (`AFRX_RING` 4096 + drops) y modulador GMSK BT=0.5 / FM-RAM TX.
  - `platform/drivers/baseband/fd6818/fd6818.c` & `.h` — Transceptor FD6818/FD6818B (`CONFIG_AM_RX`, Tone1 DDS y `fd6818_set_freq_live`).
  - `platform/drivers/baseband/Modulator_HRC7000.cpp` & `Demodulator_HRC7000.cpp` — Enlace M17 TX/RX.
- **D-Star *clean-room* GPLv3 (`openrtx/src/protocols/DSTAR/`):**
  - `dstar_fec.c/.h`, `dstar_proto.c/.h`, `dstar_gmsk.c/.h`, `dstar_vocoder.c/.h`, `dstar_ambe_tables.h`, `dstar_codec_worker.cpp/.h`.
  - `openrtx/src/rtx/OpMode_DSTAR.cpp`.
- **Satélites (`v0.4.0`):**
  - `openrtx/include/core/sat_sgp4.h`, `sat_store.h`, `sat_tracker.h`.
  - `openrtx/src/core/sat_sgp4.c`, `sat_store.c`, `sat_tracker.c`.
  - `openrtx/src/ui/default/ui_sat.c`, `tools/satelites-keps.py`.
- **Audio, RTOS y Núcleo:**
  - `platform/drivers/audio/audio_DM32UV.cpp`, `inputStream_HD2.cpp`, `outputStream_DM32UV.cpp`.
  - `openrtx/src/core/audio_codec.c`, `audio_path.cpp`, `threads.c`, `openrtx/include/core/threads.h`.
  - `openrtx/src/rtx/rtx.cpp`, `OpMode_FM.cpp`, `OpMode_M17.cpp`, `openrtx/src/protocols/APRS/aprs.c`.
  - `platform/targets/DM-32UV/codec2_fixed/` (helpers MIT aislados para M17).
- **Plataforma, Calibración y UI:**
  - `platform/targets/DM-32UV/platform.c`, `pinmap.h`, `hwconfig.h`, `hwconfig.c`.
  - `platform/drivers/NVM/nvmem_DM32UV.c` (`nvm_satRead`/`nvm_satWrite` en `0xFE8000–0xFEFFFF`), `baofeng_cal.c`.
  - `platform/drivers/GPS/gps_DM32UV.c`.
  - `openrtx/include/core/settings.h`, `openrtx/src/ui/default/ui.c`, `ui_main.c`, `ui_menu.c`.
  - `tests/unit/dm32uv_dsp_test.cpp`.
