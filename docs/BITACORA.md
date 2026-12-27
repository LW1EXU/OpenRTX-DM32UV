# Bitácora Técnica Paso a Paso — OpenRTX DM-32UV

Registro cronológico e incremental de cada paso de diseño, código, compilación, verificación y prueba en campo.
Usar `bash tools/registrar-paso.sh ...` para agregar entradas nuevas al final de este archivo.

---

## PASO #001 | 2026-12-12 | v0.2.0-alpha.1 | BASE — Port inicial FM + M17 + D-Star en DM-32UV

- **Contexto:** `fw:all-in-fm-m17-dstar@0bf9c17e` | Base sobre port HD2 + RadioFoundry specs.
- **Detalle:** Primer firmware funcional con pantalla ST7789V 240×320, teclado 5×4, perilla rotativa, EEPROM en `0xFE0000–0xFEFFFF`, FD6818A/B, HR_C7000 baseband, FM, M17 y D-Star AMBE-2400 punto fijo.
- **Verificación:** 12/12 Catch2, 4/4 QEMU, flasheado (`52/52` sectores).
- **Siguiente paso:** Corregir hallazgos de las primeras pruebas reales en campo (Plan v1).

## PASO #002 | 2026-12-13 | v1 | CODE+FLASH — Plan v1: LED FM, UI grande, S-Meter inferior, Dual Watch, GPS, APRS y Reflectores

- **Contexto:** `fw:all-in-fm-m17-dstar`
- **Detalle:** Corregido LED verde pegado en FM RX; S-Meter y barra de volumen/squelch movidos a la parte inferior con escala S0..S9+20; tipografía y layout escalados para 240×320; Dual Watch VFO A/B; driver GPS `ATGM336H`; soporte inicial APRS TX/RX; menú Reflector para D-Star y M17; despertar de backlight.
- **Verificación:** 13/13 Catch2, 4/4 QEMU, flasheado al handy.
- **Siguiente paso:** Resolver M17 TX, optimización MBE D-Star, APRS RX visible y barra de volumen (Plan v2).

## PASO #003 | 2026-12-13 | v2 | CODE+FLASH — Plan v2: M17 TX wideband + HW 4FSK, MBE Opt D-Star, APRS TX Delay 0–500 ms y Last Heard

- **Contexto:** `fw:all-in-fm-m17-dstar` | Binario: `296 216 B`
- **Detalle:** Eliminado race mic/FM_PTT en M17 TX; agregados `FM_DEV_COEF=0xF0A20` (25 kHz) + motor alternativo `HW 4FSK` + `TX Pol`/`RX Pol` independientes + `TX Test`; agregado HPF 236 Hz + AGC Q8 TX + PLC nativo RX en D-Star MBE; agregado `TX Delay` 0–500 ms y pantalla `Menu → APRS` (*Last Heard*); visible la línea de volumen (`Spk Gain` + `Vol Bar`); despertar con pantalla bloqueada.
- **Verificación:** 13/13 Catch2, 4/4 QEMU, flasheado (`73/73` sectores).
- **Resultado en campo (usuario):** M17 TX **"espectacular"**, D-Star muy bien, barra de volumen visible; pero APRS TX salía con zumbido, APRS RX no decodificaba, M17 RX tenía voz ronca, reflectores no linkeaban y el handy se bloqueaba con LED rojo fijo sin apagar por perilla.
- **Siguiente paso:** Resolver APRS TX/RX, M17 RX, reflectores y auditar completamente el bloqueo (v3).

## PASO #004 | 2026-12-13 | v3 | CODE — Mejoras de RF/DSP: APRS Tone1 DDS + I/Q 6 slicers, M17 SoftDemod8k/SoftViterbi/FIFO y Reflectores

- **Contexto:** `fw:all-in-fm-m17-dstar`
- **Detalle:**
  1. APRS TX pasado a hardware Tone1 DDS del FD6818 (`0x70`/`0x71`, `0x30=0xC3FA`, ganancia 66, 1200 baud por `miosix::getTime()`).
  2. APRS RX reescrito con demodulador en cuadratura I/Q de 6 slicers (-3 dB..+6 dB twist) + contador diagnóstico `AF: F: E:`.
  3. M17 RX: `PROMPT_CHUNK` bajado de 32 a 16 muestras (evita overflow FIFO de 32 B), `BUF_SIZE` Codec2 subido de 4 a 16 tramas + prebuffer de 2 tramas, RX IF `bw_fm_25k`, nuevo `SoftDemod8k.hpp` + `SoftViterbi` con métrica `uint32_t`.
  4. Reflectores: corregido `state.txDisable` al volver de `MENU_REFLECTOR` en `ui.c`, `RPT1`/`RPT2` columna 8 + `DSTAR_FLAG_REPEATER` + preámbulo 120 ms en D-Star, y `"UNLINK"` + ventana de 250 ms post-PTT en M17.
- **Archivos:** `fd6818.h/.c`, `aprs.h/.c`, `radio_DM32UV.cpp`, `hrc7000_dm32.cpp`, `outputStream_DM32UV.cpp`, `audio_codec.c`, `Viterbi.hpp`, `FrameDecoder.hpp/.cpp`, `SoftDemod8k.hpp`, `Demodulator_HRC7000.cpp`, `OpMode_M17.cpp`, `OpMode_DSTAR.cpp`, `OpMode_FM.cpp`, `ui.c`, `ui_menu.c`, `reflectors.c`, `dm32uv_dsp_test.cpp`.
- **Verificación:** 13/13 Catch2, C-SKY OK, 4/4 QEMU.
- **Siguiente paso:** Auditoría completa de estabilidad antes de flashear v3.

## PASO #005 | 2026-12-13 12:38 -0300 | v3 | CODE+TEST — Auditoría integral de estabilidad, deadlocks, stacks y apagado seguro

- **Contexto:** `fw:all-in-fm-m17-dstar@0bf9c17e` | Binario: `299 960 B (sha256:7940e523b506)`
- **Detalle:**
  1. Corregido deadlock probado en M17/D-Star TX: `fmtxStart()` lee `PCM_EN` real en HW, `fmtxStop()` nunca apaga `PCM_EN` si `AUDIO_CONTROL_CAP` sigue activo, `hd2mic_sync()` usa `IRQglobalIrqUnlockAndTimedWait` (100 ms) y registra `HD2_IRQ_PCM_CAP` una sola vez.
  2. Eliminado race `pthread_detach`/`pthread_join` en `audio_codec.c` (`threadJoinable` + `activeStream` terminado antes de `pthread_join`).
  3. Eliminado stack overflow de `rtx_thread`: buffers grandes de `FrameDecoder`, `OpMode_M17` (`m17ProbeDec`) y `SoftDemod8k` movidos fuera del stack; `RTX_THREAD_STKSIZE` 4 KB → 8 KB, `UI_THREAD_STKSIZE` 2 KB → 3 KB.
  4. Agregados timeouts en `fmtxPushSymbol`/`afsk_push_pcm` (250 ms) y `pushPromptChunk` (60 ms), mutex en `audio_path.cpp`, verificación `radio_getStatus() == TX` en los 3 modos, filtrado de byte `0x00` BREAK UART0 en `platform_getPttStatus()` y lectura *lock-free* de perilla de apagado en `main_thread` + corte inmediato de PA en `platform_terminate()`.
- **Archivos:** `inputStream_HD2.cpp`, `hrc7000_dm32.cpp`, `outputStream_DM32UV.cpp`, `audio_codec.c`, `audio_path.cpp`, `threads.h`, `threads.c`, `FrameDecoder.hpp/.cpp`, `SoftDemod8k.hpp`, `OpMode_M17.cpp`, `OpMode_DSTAR.cpp`, `OpMode_FM.cpp`, `Modulator_HRC7000.cpp`, `radio_DM32UV.cpp`, `platform.c`, `tests/qemu/ajustes.sh`.
- **Verificación:** Catch2 `13/13 OK`, C-SKY `299 960 B` (0 errores), QEMU `4/4 PASA`, `pad_conflict=0`, `93 112 B` heap libre.
- **Siguiente paso:** Flashear v3 al DM-32UV y probar en campo.

## PASO #006 | 2026-12-13 12:46 -0300 | v3 | FLASH+CAMPO — Flasheo v3 (74/74 sectores) y diagnóstico de APRS RX

- **Contexto:** `fw:all-in-fm-m17-dstar@0bf9c17e` | Binario: `299 960 B (sha256:7940e523b506)`
- **Detalle:** Flasheo exitoso en `/dev/ttyUSB0` (`74/74` sectores verificados en 23 s). Feedback del usuario: el decodificador de APRS RX sigue sin decodificar en campo; solicita además: (a) infraestructura de registro paso a paso para continuidad entre modelos, (b) análisis completo de capacidades hardware del DM-32UV (sin DMR), (c) más rangos de potencia incluyendo mínimo en mW hasta 10 W, y (d) ampliar APRS TX Delay hasta 1000 ms.
- **Causa raíz hallada para APRS RX:** en `OpMode_FM`, el FD6818 seguía en `FD6818_MODE_FM` (no entrega I/Q al ADC RF del HR_C7000) y `FM_BANDWIDTH` quedaba en `0x4F` en vez de `0x00` plano; además `SPK_SOURCE=1` conmutaba al abrir squelch. La solución probada es activar `FD6818_MODE_DMR` (ruta I/Q que ya funciona en M17/D-Star) + `FM_BANDWIDTH=0x00` cuando `APRS En = On` en FM, reproduciendo el audio FM por el DAC interno del HR_C7000 (`SPK_SOURCE=0`, `AUDIO_CONTROL_FM_PLAY`).
- **Archivos:** `AGENTS.md`, `OpenRTX-DM32UV/AGENTS.md`, `docs/ESTADO_ACTUAL.md`, `docs/BITACORA.md`, `tools/registrar-paso.sh`, `docs/PLAN_V4.md`.
- **Verificación:** Infraestructura de continuidad creada; plan v4 listo para aprobación.
- **Siguiente paso:** Aprobar `PLAN_V4.md` (definir alcance exacto de v4) y comenzar ejecución del Bloque A (APRS RX I/Q, TX Delay 1000 ms, rangos de potencia mW..10 W).

## PASO #007 | 2026-12-13 13:28:40 -0300 | v4 | CODE — Implementacion completa Plan v4 (Bloque A + Bloque B + AM Banda Aerea 108-136 MHz)

- **Contexto:** `fw:all-in-fm-m17-dstar@0bf9c17e (53 modificados)` | Binario: `305120 B (sha256:4b3f37cbed70)`
- **Detalle:** A1: Ruta APRS RX por I/Q FD6818_MODE_DMR -> HR_C7000 RF_ADC -> MODEM_FM_RX_AUDIO plano 8 kHz + audio parlante via DAC interno (SPK_SOURCE=0, AUDIO_CONTROL_FM_PLAY), rxSleep protegido, diagnostico en vivo L:<afLvl> en Menu->APRS. A2: APRS TX Delay ampliado a 0..1000 ms (nrziBuf 640 B / 5120 bits). A3: 9 niveles de potencia calibrados (50/100/250/500 mW, 1/2.5/5/8/10 W) via bf_cal_power + bf_cal_power_level(0..8), selector en Macro 6 y Settings->Radio->Power, y diagnostico PA DAC en Menu->Info. B1: TOT (Off/30/60/120/180/300 s, default 180 s) + BCL en los 3 modos con banner rojo en UI. B2: Key Beep, Roger Beep y Alert Beep (TOT/BCL) en bloques FIFO de 16 muestras sin bloquear cuando PTT sigue apretado en alerta. B3: Locator Maidenhead 6 caracteres (ej. GF05tj) en Menu->GPS + APRS SmartBeaconing en threads.c. C1: AM Banda Aerea RX-only (108-136 MHz) con CONFIG_AM_RX=1 activo (fix guard #ifndef en fd6818/config.h), AGC 42 pasos, badge AM AIR [RX] y Settings->Radio->AM Airband.
- **Archivos:** settings.h, rtx.h, rtx.cpp, threads.c, aprs.h, aprs.c, OpMode_FM.cpp, OpMode_M17.cpp, OpMode_DSTAR.cpp, radio_DM32UV.cpp, audio_DM32UV.cpp, fd6818/config.h, dm32uv_stubs.c, hwconfig.c, CMakeLists.txt, ui_default.h, ui.c, ui_main.c, ui_menu.c, dm32uv_dsp_test.cpp
- **Verificación:** Catch2 13/13 OK; C-SKY build limpio 305120 B (0 errores, CONFIG_AM_RX=1 verificado); QEMU 4/4 PASA (arranque, teclas, ajustes, modos, pad_conflict=0, heap libre 93112/98168 B); capturas teclas/hoja.png y modos/hoja.png inspeccionadas sin solapes.
- **Siguiente paso:** Confirmacion del usuario para flashear v4 en /dev/ttyUSB0 y pruebas en campo (APRS RX/TX 1000 ms, potencias 50 mW..10 W, TOT/BCL/Roger Beep, GPS Maidenhead y AM Banda Aerea).

## PASO #008 | 2026-12-13 13:33:17 -0300 | v4 | FLASH — Flasheo exitoso de v4 en Baofeng DM-32UV (/dev/ttyUSB0)

- **Contexto:** `fw:all-in-fm-m17-dstar@0bf9c17e (53 modificados)` | Binario: `305120 B (sha256:4b3f37cbed70)`
- **Detalle:** Flasheado build_dm32uv/openrtx_dm32uv.bin (305120 B, 75 sectores 0x00C000-0x056FFF, SHA-256 4b3f37cbed70aa103f6f35b1676630d17225e87c42c1d0ad9f6ad993f475d181) en /dev/ttyUSB0 a 250000 baud sin tocar bootloader (< 0xC000) ni data flash.
- **Archivos:** build_dm32uv/openrtx_dm32uv.bin, releases/registro-flasheos.txt
- **Verificación:** 75/75 sectores escritos y comparados OK en 23 s (JEDEC c84014).
- **Siguiente paso:** Pruebas en campo de v4 (APRS RX I/Q + TX 1000 ms, potencias 50 mW..10 W, TOT/BCL/Roger Beep, GPS Maidenhead, AM Banda Aerea) y consolidacion en repositorio unico GitHub.

## PASO #009 | 2026-12-13 13:47:04 -0300 | v4 | CODE — Consolidacion en monorepo unico (sin submodulos) + release v0.3.0 commiteado

- **Contexto:** `repo:main@308a1df (0 modificados)` | Binario: `305120 B (sha256:4b3f37cbed70)`
- **Detalle:** firmware/ y miosix-kernel/ convertidos de submodulos a carpetas del repo LW1EXU/OpenRTX-DM32UV (firmware all-in-fm-m17-dstar@0bf9c17e + 53 cambios v3/v4; miosix main@593d4d4a). Commit 308a1df con release v0.3.0 (sha256 4b3f37cbed70, igual al binario flasheado), AGENTS.md, ESTADO_ACTUAL, BITACORA, PLAN_V4 y registrar-paso.sh. Push pendiente: el entorno no tiene credenciales de GitHub (HTTPS sin token, sin SSH ni gh).
- **Archivos:** .gitmodules (borrado), firmware/, miosix-kernel/, .gitignore, README.md, CHANGELOG.md, docs/, tools/, tests/qemu/, releases/v0.3.0/
- **Verificación:** sha256 release == build flasheado; git status limpio
- **Siguiente paso:** git push origin main con credenciales del usuario; luego pruebas en campo de v4

## PASO #010 | 2026-12-13 18:14:21 -0300 | v0.3.1-dev | arreglo — APRS TX: causa encontrada (desviación) con banco por cable

- **Contexto:** `-` | Binario: `308664 B (sha256:87d7a8cf0d3f)`
- **Detalle:** Rama aprs-tx-banco desde v0.3.0. Modo banco: órdenes TX por cable, paquetes >BANCO #n. TX del handy siempre completo (bits 666/666, atraso máx ~108 us); un tercer equipo oye todos perfectos. OpenDMR (filtro angosto) decodifica según nivel DDS: 20-45 12/12, 55 0/3, 66 ~3/20, 90 0/3. Se fija 32. Descartado: RX Save (con OFF igual fallaba). Pendiente aparte: wakeFd (los flags de sueño se bajan sin despertar el FD6818).
- **Archivos:** radio_DM32UV.cpp, rtx.cpp, platform.c, fd6818.c/.h
- **Verificación:** Banco en campo 47 paquetes; Catch2 13/13; QEMU 4/4
- **Siguiente paso:** Grabar v0.3.0+APRS 32 y probar beacon real desde el menú.

## PASO #011 | 2026-12-13 18:20:29 -0300 | v0.3.1-dev | prueba — APRS TX nivel 32 confirmado en campo

- **Contexto:** `-` | Binario: `308664 B (sha256:87d7a8cf0d3f)`
- **Detalle:** v0.3.0 + APRS DDS nivel 32 (87d7a8cf, 76/76 verificados). Beacons desde el menú, sin cable: OpenDMR los decodifica todos. El usuario: 'anda fenómeno, perfecto'.
- **Archivos:** build_dm32uv/openrtx_dm32uv.bin
- **Verificación:** Campo: beacons reales decodificados por DM-32UV con OpenDMR
- **Siguiente paso:** Elegir la próxima mejora a sumar de a una sobre esta base.

## PASO #012 | 2026-12-24 22:02:53 -0300 | v0.3.2 | CODE — Fixes estabilidad base + retuneFast FD6818 sobre v0.3.1 limpio

- **Contexto:** `repo:main@f03b289 (10 modificados)` | Binario: `310432 B (sha256:1eba6ccd90c7)`
- **Detalle:** Archivada rama vieja (archivo/dstar-viejo-v0.3.2dev) y reiniciado limpio desde v0.3.1. Implementado: (1) wakeFdIfSleeping() en radio_DM32UV.cpp para despertar FD6818 al salir de RX Save; (2) fd6818_set_freq_live() y radio_dm32uv_retuneFast() para Doppler sin cortes; (3) limpieza de dstarOk/lsfOk al cambiar de modo en rtx.cpp; (4) cola de eventos de UI protegida con mutex, fusion de EVENT_STATUS y drenado de hasta 8 eventos/vuelta en ui.c/threads.c.
- **Archivos:** fd6818.h, fd6818.c, radio_DM32UV.cpp, rtx.cpp, threads.c, ui.c, docs/ESTADO_ACTUAL.md, docs/VERSIONES.md, releases/v0.3.2/
- **Verificación:** Catch2 13/13 OK; C-SKY 310432 B (0 errores); QEMU modos PASA + arranque/teclas/perilla 84 MHz OK, heap 92088/97144 B, pad_conflict=0
- **Siguiente paso:** Confirmar con usuario si flashea/prueba v0.3.2 o avanza directo a v0.4.0 (reemplazo completo clean-room GPLv3 de D-Star).

## PASO #013 | 2026-12-25 00:49:53 -0300 | v0.3.2 | FLASH — Flasheo exitoso de v0.3.2 en Baofeng DM-32UV (/dev/ttyUSB0)

- **Contexto:** `repo:main@fe4c672 (2 modificados)` | Binario: `310432 B (sha256:1eba6ccd90c7)`
- **Detalle:** Flasheado releases/v0.3.2/openrtx-dm32uv-v0.3.2.bin (310432 B, 76/76 sectores 0x00C000-0x057FFF, SHA-256 1eba6ccd90c78262eb5aae721664b23eff72a5486a887fbbb033c8add35607d0) en /dev/ttyUSB0 a 250000 baud (JEDEC c84014) en 24 s.
- **Archivos:** releases/v0.3.2/openrtx-dm32uv-v0.3.2.bin, releases/registro-flasheos.txt
- **Verificación:** 76/76 sectores escritos y verificados OK en 24 s
- **Siguiente paso:** Prueba rapida en campo de v0.3.2 (teclas/perilla, RX Save, cambio de modos) y arrancar v0.4.0 (reemplazo completo clean-room GPLv3 de D-Star).

## PASO #014 | 2026-12-25 01:21:34 -0300 | v0.4.0 | BUILD — Release v0.4.0: D-Star clean-room GPLv3 + Modalidad Satelites verificada en 3 niveles

- **Contexto:** `repo:main@fe4c672 (69 modificados)` | Binario: `358456 B (sha256:743d20fbab50)`
- **Detalle:** Reemplazo completo clean-room GPLv3 del stack D-Star (Golay O(1), Viterbi soft, GMSK BT=0.5 8kHz soft, AMBE-2400 en hilo dedicado dstar_codec_worker, AFRX_RING 4096) + Modalidad completa de Satelites (SGP4 WGS-72, pases 24h con paso adaptativo, SatStore CRC-16 en 0xFE8000-0xFEFFFF, Doppler RX/TX en vivo + RIT perilla, ISS APRS ARISS, UI OpenRTX radar polar/lista/ajustes y tools/satelites-keps.py). Fix preventivo en QEMU: eliminado sat_blob_t del stack de sat_store_init y ampliado UI_THREAD_STKSIZE a 4096 B; corregido TEXT_ALIGN_RIGHT/CENTER en ui_sat.c.
- **Archivos:** firmware/openrtx/src/protocols/DSTAR/, OpMode_DSTAR.cpp, hrc7000_dm32.cpp/.h, codec2_fixed/, sat_sgp4.c/.h, sat_store.c/.h, sat_tracker.c/.h, ui_sat.c, ui.c, ui_default.h, rtx.cpp, threads.c/.h, nvmem_DM32UV.c, platform.c, dm32uv_dsp_test.cpp, tools/satelites-keps.py, releases/v0.4.0/, docs/ESTADO_ACTUAL.md, docs/VERSIONES.md
- **Verificación:** Catch2 13/13 OK (dm32uv_dsp_test 172 aserciones/9 casos); C-SKY 358456 B (0 errores); QEMU modos PASA (17 pantallas) + v040-sat PASA (24 pantallas visuales verificadas, 84 MHz, heap 75704/80760 B, pad_conflict=0, unimp=0)
- **Siguiente paso:** Esperar confirmacion del usuario para flashear releases/v0.4.0/openrtx-dm32uv-v0.4.0.bin en /dev/ttyUSB0 y luego iterar mejoras de campo en v0.4.1+.

## PASO #015 | 2026-12-25 01:25:16 -0300 | v0.4.0 | FLASH — Flasheo exitoso de v0.4.0 en Baofeng DM-32UV (/dev/ttyUSB0)

- **Contexto:** `repo:main@98cf517 (3 modificados)` | Binario: `358456 B (sha256:743d20fbab50)`
- **Detalle:** Flasheado releases/v0.4.0/openrtx-dm32uv-v0.4.0.bin (358456 B, 88/88 sectores 0x00C000-0x063FFF, SHA-256 743d20fbab500463fd1e5077d9f072b2df7cbe3e3de61aa54239504f0efc702a) en /dev/ttyUSB0 a 250000 baud (JEDEC c84014) en 28 s.
- **Archivos:** releases/v0.4.0/openrtx-dm32uv-v0.4.0.bin, releases/registro-flasheos.txt, docs/ESTADO_ACTUAL.md
- **Verificación:** 88/88 sectores escritos y verificados OK en 28 s
- **Siguiente paso:** Pruebas en campo de D-Star (RX/TX con ID-51/hotspot, fluidez UI) y Satelites (radar polar, Doppler, carga TLE/RTC por USB) para armar sub-updates v0.4.1+.

## PASO #016 | 2026-12-25 02:31:58 -0300 | v0.4.1 | BUILD — Release v0.4.1: Precision SGP4 Vallado, orden estricto de pases y cuenta regresiva en vivo

- **Contexto:** `repo:main@05de9ee (13 modificados)` | Binario: `360304 B (sha256:6ccfd7dfbcc9)`
- **Detalle:** Corregido A3OVK2 (+0.00469013944) con precision sub-milimetrica vs Vallado #00005; reescrito predictor sat_predict_next_pass (paso seguro 30/60/120s, biseccion 12 iter, barrido 20s desde curAos hasta 120m MEO, recuperacion pase en descenso, guarda |tsince|<=365d); busqueda 48h y orden cronologico estricto LIVE->aosJd ascendente; cuenta regresiva en vivo 1Hz con auto-reordenamiento y ventana local Pass HH:MM-HH:MM (Xm); TLEs reales CelesTrak 2026.358 precargados (NORAD IO-117 53109) con migracion QTH v1->v2 y fallback nominal sin RTC.
- **Archivos:** sat_sgp4.c/.h, sat_store.c/.h, sat_tracker.c/.h, ui_sat.c, dm32uv_dsp_test.cpp, tools/satelites-keps.py, releases/v0.4.1/, docs/ESTADO_ACTUAL.md, docs/VERSIONES.md
- **Verificación:** Catch2 13/13 OK (dm32uv_dsp_test 197 aserciones/9 casos); C-SKY 360304 B (0 errores); QEMU modos PASA (23 pantallas) + v041-sat PASA (84 MHz, heap 74680/79736 B, pad_conflict=0, unimp=0)
- **Siguiente paso:** Esperar confirmacion del usuario para flashear releases/v0.4.1/openrtx-dm32uv-v0.4.1.bin en /dev/ttyUSB0.

## PASO #017 | 2026-12-25 02:34:26 -0300 | v0.4.1 | FLASH — Flasheo exitoso de v0.4.1 en Baofeng DM-32UV (/dev/ttyUSB0)

- **Contexto:** `repo:main@3d62147 (3 modificados)` | Binario: `360304 B (sha256:6ccfd7dfbcc9)`
- **Detalle:** Flasheado releases/v0.4.1/openrtx-dm32uv-v0.4.1.bin (360304 B, 88/88 sectores 0x00C000-0x063FFF, SHA-256 6ccfd7dfbcc992c94ab88ac74401aa7db0b34aa61d18d701faf7fd472f5eb9ca) en /dev/ttyUSB0 a 250000 baud (JEDEC c84014) en 28 s.
- **Archivos:** releases/v0.4.1/openrtx-dm32uv-v0.4.1.bin, releases/registro-flasheos.txt, docs/ESTADO_ACTUAL.md
- **Verificación:** 88/88 sectores escritos y verificados OK en 28 s
- **Siguiente paso:** Validar en campo orden de pases y precision de tiempos de Satelites (y pruebas D-Star) para eventual v0.4.2.

## PASO #018 | 2026-12-25 02:49:26 -0300 | v0.4.2 | BUILD — Release v0.4.2: Menu Satelites instantaneo (cache 1h + SGP4 rapido sin FPU)

- **Contexto:** `repo:main@693b436 (9 modificados)` | Binario: `363896 B (sha256:3f6413a6fc8b)`
- **Detalle:** Cache completa de 1 hora (lista + sat_pass_t con arco polar); sat_tracker_startWithPass() abre cualquier satelite en <1ms sin repetir barrido 48h; ESC y reingreso al menu en 0ms; solo recalcula 1 satelite al terminar LOS; Settings Sat solo graba flash si se cambio algo; motor sgp4_sin_el_fast() sin pow()/atan2()/asin()/velocidad y con observador precacheado + deduplicacion NORAD (~10x mas rapido en C-SKY 84 MHz con precision identica al segundo).
- **Archivos:** sat_sgp4.c, sat_tracker.c/.h, ui_sat.c, ui.c, releases/v0.4.2/, docs/ESTADO_ACTUAL.md, docs/VERSIONES.md
- **Verificación:** Catch2 13/13 OK (197 aserciones/9 casos); C-SKY 363896 B (0 errores); QEMU modos PASA (17 pantallas) + v042-sat PASA (Satellites->Track->ESC->Track, 84 MHz, heap 72632/77688 B, pad_conflict=0, unimp=0)
- **Siguiente paso:** Esperar confirmacion del usuario para flashear releases/v0.4.2/openrtx-dm32uv-v0.4.2.bin en /dev/ttyUSB0.

## PASO #019 | 2026-12-25 02:52:56 -0300 | v0.4.2 | FLASH — Flasheo exitoso de v0.4.2 en Baofeng DM-32UV (/dev/ttyUSB0)

- **Contexto:** `repo:main@8f0dba0 (3 modificados)` | Binario: `363896 B (sha256:3f6413a6fc8b)`
- **Detalle:** Flasheado releases/v0.4.2/openrtx-dm32uv-v0.4.2.bin (363896 B, 89/89 sectores 0x00C000-0x064FFF, SHA-256 3f6413a6fc8b7a853984e506e4f79a66e67d7a181d16c2d105e5a9b00032753e) en /dev/ttyUSB0 a 250000 baud (JEDEC c84014) en 28 s.
- **Archivos:** releases/v0.4.2/openrtx-dm32uv-v0.4.2.bin, releases/registro-flasheos.txt, docs/ESTADO_ACTUAL.md
- **Verificación:** 89/89 sectores escritos y verificados OK en 28 s
- **Siguiente paso:** Validar en campo la fluidez instantanea de Satelites (cache 1h + SGP4 rapido) y pruebas D-Star.

## PASO #020 | 2026-12-25 03:01:33 -0300 | v0.4.3 | BUILD — Release v0.4.3: Fix jitter GPS en Satelites (enclavamiento 10 km + actualizacion manual con *)

- **Contexto:** `repo:main@30e28bc (10 modificados)` | Binario: `364032 B (sha256:83f3469532b2)`
- **Detalle:** Agregado sat_store_updateGpsCache() silencioso (no incrementa storeRev) y enclavamiento de coordenadas GPS con histeresis ~10 km (0.1 deg) en sat_tracker_resolveObs(), eliminando el recalculo continuo de pases por jitter del ATGM336H; '*' en MENU_SAT_LIST llama a sat_tracker_syncGpsNow() y recalcula pases a demanda.
- **Archivos:** sat_store.c/.h, sat_tracker.c/.h, ui_sat.c, dm32uv_dsp_test.cpp, releases/v0.4.3/, docs/ESTADO_ACTUAL.md, docs/VERSIONES.md
- **Verificación:** Catch2 13/13 OK (205 aserciones/9 casos, incluye test histeresis GPS); C-SKY 364032 B (0 errores); QEMU modos PASA + v043-sat PASA (84 MHz, heap 72632/77688 B, pad_conflict=0, unimp=0)
- **Siguiente paso:** Esperar confirmacion del usuario para flashear releases/v0.4.3/openrtx-dm32uv-v0.4.3.bin en /dev/ttyUSB0.

## PASO #021 | 2026-12-25 03:03:02 -0300 | v0.4.3 | BUILD — Ajuste v0.4.3: refresco automatico de GPS y pases cada 25 minutos

- **Contexto:** `repo:main@f1cbef6 (7 modificados)` | Binario: `364032 B (sha256:a16aa7b5a156)`
- **Detalle:** Ajustado SAT_CACHE_TTL_DAYS a 25 minutos (1500 s) en ui_sat.c con sat_tracker_syncGpsNow() integrado en refreshListAt(), manteniendo el enclavamiento anti-jitter en el intervalo y actualizacion manual inmediata con '*'.
- **Archivos:** ui_sat.c, releases/v0.4.3/, docs/ESTADO_ACTUAL.md, docs/VERSIONES.md
- **Verificación:** Catch2 13/13 OK (205 aserciones/9 casos); C-SKY 364032 B (sha256:a16aa7b5a156, 0 errores)
- **Siguiente paso:** Esperar confirmacion del usuario para flashear releases/v0.4.3/openrtx-dm32uv-v0.4.3.bin en /dev/ttyUSB0.

## PASO #022 | 2026-12-25 03:05:52 -0300 | v0.4.3 | FLASH — Flasheo exitoso de v0.4.3 en Baofeng DM-32UV (/dev/ttyUSB0)

- **Contexto:** `repo:main@5ea7d44 (3 modificados)` | Binario: `364032 B (sha256:a16aa7b5a156)`
- **Detalle:** Flasheado releases/v0.4.3/openrtx-dm32uv-v0.4.3.bin (364032 B, 86 escritos / 89 verificados 0x00C000-0x064FFF, SHA-256 a16aa7b5a1566347dc1687498ab543c8fd75815675f51238c7bed04bfec08e67) en /dev/ttyUSB0 a 250000 baud (JEDEC c84014) en 27 s.
- **Archivos:** releases/v0.4.3/openrtx-dm32uv-v0.4.3.bin, releases/registro-flasheos.txt, docs/ESTADO_ACTUAL.md
- **Verificación:** 89/89 sectores verificados OK en 27 s
- **Siguiente paso:** Validar en campo Satelites con GPS enganchado (0 jitter, refresco cada 25 min o con '*') y pruebas D-Star.

## PASO #023 | 2026-12-25 04:59:12 -0300 | v0.4.4 | BUILD — Calibración audio TX D-Star AMBE-2400 y micrófono (HPF 79 Hz + AGC RMS)

- **Contexto:** `repo:main@d7fc5fe (8 modificados)` | Binario: `365608 B (sha256:321b15f8d4c5)`
- **Detalle:** Diagnosticado sobre banco en vivo (0.0% BER en WPSD e ID-51a, maxUs=4000 us) y reproducido en Linux sobre voz real: (1) escala FFT->logAmp exacta (+1736, sin boost +4.5 dB ni sobre-ganancia unvoiced ENBW), bajando saturación b[2]>=62 de 59.4% a 0.9%; (2) detector de sonoridad MBE armónico-vs-valle (+/-1 bin) por cuartiles de 1 kHz con histéresis, subiendo bandas sonoras de 1.78 a 3.46/8 y eliminando el trémolo de 25 Hz; (3) pitch anti-octava (picos locales + sesgo anti-formante + guarda 95% + continuidad +/-4 lags) y hangover de silencio 120 ms antes de b[0]=124; (4) HPF mic 236->79 Hz y AGC por RMS (objetivo ~3400).
- **Archivos:** dstar_vocoder.h, dstar_vocoder.c, dstar_codec_worker.cpp, dm32uv_dsp_test.cpp, releases/v0.4.4/, docs/{ESTADO_ACTUAL,VERSIONES,BITACORA}.md
- **Verificación:** Catch2 13/13 OK (dm32uv_dsp_test: 242 assertions en 9 cases) + escucha directa Linux sobre voz real; C-SKY 365 608 B (0 errores); QEMU modos PASA (pad_conflict=0, heap 72632/77688 B).
- **Siguiente paso:** Esperar confirmación del usuario para flashear releases/v0.4.4/openrtx-dm32uv-v0.4.4.bin y grabar nueva prueba TX en ID-51a.

## PASO #024 | 2026-12-25 05:04:52 -0300 | v0.4.4 | FLASH — Flash v0.4.4 en DM-32UV (/dev/ttyUSB0)

- **Contexto:** `repo:main@607155d (4 modificados)` | Binario: `365608 B (sha256:321b15f8d4c5)`
- **Detalle:** Flasheado releases/v0.4.4/openrtx-dm32uv-v0.4.4.bin (365 608 B, SHA-256 321b15f8d4c59a2b...). 87 sectores escritos, 90/90 verificados idénticos en 27 s.
- **Archivos:** docs/{ESTADO_ACTUAL,VERSIONES,BITACORA}.md
- **Verificación:** 87 sectors written, all 90 the same as the file, 27 s
- **Siguiente paso:** Grabar nueva prueba OpenRTX v0.4.4 TX -> ID-51a RX y chequear maxUs en DS.

## PASO #025 | 2026-12-25 21:29:09 +0000 | v0.4.4 | CODE — Reorganización del repositorio, autoría unificada y guías para otros usuarios

- **Contexto:** `repo:nuevo@18d63d2 (49 modificados)` | Binario: `sin binario`
- **Detalle:** main pasa a la línea v0.4.4; la anterior queda en archivo/dstar-viejo-v0.3.2dev. Historial reescrito a nombre de LW1EXU sin cambiar contenido (docs/historial/commits.md). README, instalar.md, manual.md y publicar.md nuevos. tools/respaldar.py respalda cualquier radio (huellas.txt): antes el instalador exigía las huellas del radio de LW1EXU. Arreglado el orden de versiones en instalar-dm32uv.ps1. Sin cambios en firmware/ ni miosix-kernel/.
- **Archivos:** README.md, LICENSE, AGENTS.md, CHANGELOG.md, docs/, tools/, releases/, respaldo-radio/LEEME.md
- **Verificación:** Respaldo, revisión, escritura y vuelta al original contra un radio simulado; respaldar.py sin probar en el equipo real
- **Siguiente paso:** Unir el PR 1 y probar tools/respaldar.py en un DM-32UV real

## PASO #026 | 2026-12-25 22:47:39 +0000 | v0.4.4+ | CODE — D-Star TX: codificador de voz nuevo y banco de audio en la PC

- **Contexto:** `repo:claude/project-thread-qd68ez@bd25bb7 (11 modificados)` | Binario: `369792 B (sha256:6bf6ed0e1172)`
- **Detalle:** Causa: el codificador de la v0.4.4 estimaba las amplitudes sin ajustarlas al tono y a las bandas sonoras de la misma ventana, cuantizaba sin ponderar y metía cuadros de silencio en las pausas, que cortan palabras. Ahora ajusta los armónicos por mínimos cuadrados junto con el tono y la sonoridad, elige PRBA24/58 con búsqueda ponderada y solo manda silencio con entrada digital muerta. El filtro de continua arranca en la primera muestra y el AGC espera 8 cuadros. Nivel +3 dB a propósito (por eso cambió el rango en dm32uv_dsp_test). Comandos de banco MIC ON/GET/OFF. Código propio: de OpenDMR solo se usaron sus notas y mediciones contra su ejecutable.
- **Archivos:** firmware/openrtx/src/protocols/DSTAR/, firmware/openrtx/src/rtx/rtx.cpp, firmware/tests/unit/dm32uv_dsp_test.cpp, tests/dstar/
- **Verificación:** Banco: PESQ 2,95 (v0.4.4 2,16; OpenDMR 2,97). 14/14 pruebas unitarias. Sanitizers sin avisos. C-SKY compila. QEMU: arranque, teclas y modos pasan; ajustes pasa solo con los tiempos duplicados, porque la PC usada emula lento (sin este cambio falla igual). Costo en QEMU: 628 mil instrucciones por cuadro como máximo contra 242 mil; estimado 6 a 7,5 ms. SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso de LW1EXU, instalar en el radio, leer maxUs con DS, grabar el micrófono con y sin codificar y escuchar por aire en el IC-705

## PASO #027 | 2026-12-25 23:56:09 +0000 | v0.4.4+ | CODE — D-Star TX: realce de agudos y sonoridad según un IC-705

- **Contexto:** `repo:claude/project-thread-qd68ez@b2e7617 (4 modificados)` | Binario: `379600 B (sha256:5b6fb9c050d3)`
- **Detalle:** Primera prueba por aire en el IC-705: mejor que la v0.4.4 pero tapado, robótico y algo entrecortado. Medido en el radio: micrófono bien, 8 ms como máximo por cuadro, 0 cuadros de silencio intercalados en 268. La misma voz codificada por el 705 (tramas bajadas del radio) llega con 10 a 18 dB más de agudos y 94 % de las vocales con todas las bandas sonoras, contra cerca de 50 %. Se agrega y[n] - 0,9 y[n-1] antes del AGC, se corre la escala del AGC y el umbral de sonoridad pasa de 0,42 a 0,62. Los avisos de chips quedan más lejos (1,87 bandas de 8 contra 1,31): se eligió la voz en vivo como referencia.
- **Archivos:** dstar_codec_worker.cpp, dstar_vocoder.c, tests/dstar/banco.py
- **Verificación:** Banco PASA: PESQ 2,98 (OpenDMR 2,97; v0.4.4 2,16). La grabación real del micrófono sale con balance y nivel parecidos a los del 705. SIN PROBAR por aire.
- **Siguiente paso:** Instalar con permiso de LW1EXU y comparar en el IC-705

## PASO #028 | 2026-12-27 07:12:03 +0000 | v0.4.5 | CAMPO — v0.4.5 estable: probada en el radio

- **Contexto:** `repo:claude/project-thread-qd68ez@bcef83d (9 modificados)` | Binario: `369792 B (sha256:87eaa6b3f210)`
- **Detalle:** Mismo binario que v0.4.5-alpha.1, instalado el 2026-12-26 (91 sectores comparados, 28 s). LW1EXU: arranca, FM anda y D-Star funciona muy bien. La repetidora que no abría estaba apagada.
- **Archivos:** releases/v0.4.5/, README.md, CHANGELOG.md, docs/
- **Verificación:** Uso en el radio. M17, APRS y satélites sin volver a probar (código igual a v0.4.4)
- **Siguiente paso:** Comparar el audio con OpenDMR

## PASO #029 | 2026-12-27 07:29:37 +0000 | v0.4.5+ | CODE — D-Star: reglas del chip DVSI en lugar de las de mbelib

- **Contexto:** `repo:claude/project-thread-79d4x5@f9555bc (0 modificados)` | Binario: `369760 B (sha256:3e4b671fb22b)`
- **Detalle:** VA3BPF midió en un IC-705 (OpenDMR #760) que el decodificador de DVSI no sigue a mbelib en D-Star: f0 = 2^(-(b0+195,626)/45,938), L = 0,4627/f0 (mínimo 9), predicción 0,80 en lugar de 0,65 y ganancia 2 x Dg sin memoria. Se aplican los números en código propio, al transmitir y al recibir. La ganancia sin memoria se confirmó aparte con voz de chips comerciales (ircDDBGateway): no rebota después de cada subida. Tono, armónicos y predicción faltan confirmar en el 705. El realce de agudos queda en 0,9: con las reglas nuevas sigue siendo, de los valores entre 0 y 0,9, el más parecido a la voz del 705. El banco fija la versión del receptor de comparación.
- **Archivos:** firmware/openrtx/src/protocols/DSTAR/, tests/dstar/
- **Verificación:** Banco PASA: PESQ 3,00 (v0.4.5 1,88; OpenDMR 2,97) con las reglas medidas. 13/13 pruebas unitarias. C-SKY compila (369 760 B). QEMU 4/4 con los tiempos ampliados; con los normales fallaron arranque, teclas y ajustes por la PC lenta. SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso de LW1EXU, instalar y comparar con el IC-705 al transmitir y al recibir

## PASO #030 | 2026-12-27 07:40:41 +0000 | v0.4.6 | CAMPO — v0.4.6 estable: D-Star con las reglas del chip DVSI, probada en el radio

- **Contexto:** `repo:claude/project-thread-79d4x5@df3e159 (9 modificados)` | Binario: `369760 B (sha256:3e4b671fb22b)`
- **Detalle:** Mismo binario de prueba instalado el 2026-12-27 (91 sectores verificados, 28 s). LW1EXU: funciona perfecto; pidió publicarla como estable. No detalló transmisión y recepción por separado.
- **Archivos:** releases/v0.4.6/, README.md, CHANGELOG.md, docs/
- **Verificación:** Uso en el radio en D-Star. FM, M17, APRS y satélites sin volver a probar (código igual a v0.4.5)
- **Siguiente paso:** Mejorar la voz al recibir y la recepción de señales débiles

## PASO #031 | 2026-12-27 07:49:11 +0000 | v0.4.6+ | CODE — D-Star RX: síntesis de voz nueva y filtro para señales débiles

- **Contexto:** `repo:claude/project-thread-79d4x5@92fdbef (1 modificados)` | Binario: `371648 B (sha256:dd79a8d2723e)`
- **Detalle:** Decodificador: ruido blanco con forma en frecuencia y solape para lo sordo, armónicos con desfasaje fijo, transición de 80 muestras entre cuadros, realce de formantes (TIA-102.BABA) y limitador de nivel en lugar de recorte. Demodulador: pasabajos FIR de 9 etapas a 3 kHz. Código propio a partir de algoritmos públicos.
- **Archivos:** dstar_vocoder.c/.h, dstar_gmsk.c/.h
- **Verificación:** PC: PESQ al recibir 2,88 (v0.4.6 2,54; OpenDMR 2,94). RF simulada: BER 1,1 % a 6 dB de C/N contra 3,0 % (OpenDMR 1,2 %). Banco PASA, 13/13 unitarias, sanitizers bien, C-SKY 371 648 B, QEMU 4/4 con tiempos ampliados. En la PC decodificar cuesta 1,5 veces lo de antes y la mitad que codificar (8 ms en el radio). SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso de LW1EXU, instalar y comparar la recepción con OpenDMR

## PASO #031 | 2026-12-27 07:54:16 +0000 | v0.4.6+ | CODE — APRS: SmartBeaconing según el algoritmo documentado

- **Contexto:** `repo:claude/project-thread-txfzle@f55004d (10 modificados)` | Binario: `370488 B (sha256:06a751d2e7dd)`
- **Detalle:** LW1EXU: con intervalo de 1 min solo transmite por tiempo y SmartBcn no hace nada. No se reprodujo la causa exacta: en el código, con SmartBcn activo Interval se ignora. Fallas encontradas: el rumbo salía solo de VTG (sin esa trama nunca hay giros) y pasaba a 0 con el campo vacío; giros con mínimo de 30 s y umbral fijo de 28 grados; frenar no mandaba nada; sin posición no transmitía ni avisaba. Lógica nueva en aprs_smart.c (algoritmo de HamHUD; giro 10 grados + 240/mph y 15 s, como APRSdroid). Agregados propios: baliza al detenerse 60 s, tope de 3 min en movimiento, confirmación de 3 s, umbral de giro máximo de 75 grados.
- **Archivos:** aprs_smart.c/.h, threads.c, gps.c, ui_menu.c, tests/unit/aprs_smart.cpp
- **Verificación:** 14/14 pruebas unitarias con recorridos simulados y tramas NMEA. C-SKY compila. QEMU: arranque, teclas y modos pasan; ajustes pasa solo con los tiempos ampliados, por la PC lenta (la v0.4.6, igual con esos tiempos). SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso de LW1EXU, instalar y salir a manejar con SmartBcn; confirmar que Menu > GPS muestra velocidad y rumbo

## PASO #031 | 2026-12-27 07:56:19 +0000 | v0.4.6+ | CODE — D-Star: pitido al terminar una señal, como los Icom

- **Contexto:** `repo:claude/project-thread-kn9swr@f55004d (16 modificados)` | Binario: `370272 B (sha256:1422aeec72a6)`
- **Detalle:** Reglas del Standby Beep de los manuales del IC-705 (opciones y valor de fábrica) y del ID-4100 (alarma y ventana de 5 s). dstar_standby.c decide el tono comparando URCALL con el indicativo propio; rtx_thread lo toca al cerrar el audio, 300 ms como máximo contra 512 ms de cola de recepción. El ajuste usa 2 bits que estaban reservados en settings_t: no cambia el tamaño ni se pierden los ajustes. Las frecuencias (1000 Hz, 2000 Hz y alarma 2000/1500 Hz) son nuestras: los manuales no las dan.
- **Archivos:** dstar_standby.c/.h, OpMode_DSTAR.cpp, dm32uv_stubs.c, settings.h, ui.c, ui_menu.c
- **Verificación:** 13/13 pruebas unitarias, C-SKY compila (370 272 B), QEMU 4/4. SIN PROBAR en el radio: el emulador no recibe D-Star ni reproduce el pitido
- **Siguiente paso:** Con permiso de LW1EXU, instalar y comparar los tonos con el IC-705

## PASO #031 | 2026-12-27 07:58:12 +0000 | v0.4.6+ | CODE — D-Star: carga de RPT1/RPT2 y campos vacíos

- **Contexto:** `repo:claude/project-thread-9w1dzp@68f9c80 (0 modificados)` | Binario: `369728 B (sha256:b0a13a92c6a7)`
- **Detalle:** LW1EXU: el hotspot lo escuchaba pero no salía en el reflector; RPT2 tenía '_' porque lo había borrado. Causa: confirmar un campo vacío guardaba el cursor '_', y la cabecera salía con RPT2 '_      G' en lugar de 'LW1EXU G'; MMDVMHost solo pasa a la red si RPT2 es la puerta de enlace. Al cargar RPT2 a mano ya salió en el reflector. Ahora el campo vacío queda vacío, el módulo va siempre a la columna 8, # salta al módulo y al prender se limpian los '_' y los comandos de reflector sin transmitir. Pendiente: el reflector mostró 'OpenBPX DM-;2UV' en vez de 'OpenRTX DM-32UV', un bit cambiado por letra (los tres 0 a 1 en el aire), con BER 0 en el hotspot. El BER de MMDVMHost mide solo la voz; el mensaje no lleva corrección. Causa sin determinar.
- **Archivos:** ui.c, ui_menu.c, state.c, reflectors.c/.h, dstar_proto.c/.h, dm32uv_dsp_test.cpp
- **Verificación:** 13/13 pruebas unitarias. C-SKY compila (369 728 B). QEMU 4/4, y carga de LW1EXU # B y de una licencia con dos espacios por el teclado emulado. SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso de LW1EXU, instalar. Repetir transmisiones cortas y largas y comparar el mensaje recibido para ubicar los bits cambiados

## PASO #032 | 2026-12-27 08:00:31 +0000 | v0.4.6+ | CODE — GPS: no usar una posición vieja

- **Contexto:** `repo:claude/project-thread-txfzle@aefb422 (3 modificados)` | Binario: `370480 B (sha256:da4425b0876f)`
- **Detalle:** Al apagar el GPS, o si el módulo deja de mandar GGA por 10 s, fix_quality conservaba el último valor y APRS transmitía esa posición como actual. Ahora se invalida en gps.c.
- **Archivos:** gps.c, tests/unit/aprs_smart.cpp
- **Verificación:** Prueba unitaria del apagado; el corte a los 10 s se comprobó con una prueba temporal. Resultado completo en el PR. SIN PROBAR en el radio.
- **Siguiente paso:** Instalar con permiso de LW1EXU y probar en movimiento

## PASO #032 | 2026-12-27 08:02:12 +0000 | v0.4.6+ | CODE — Avisos sonoros de TOT y BCL que no sonaban

- **Contexto:** `repo:claude/project-thread-kn9swr@4662b3a (3 modificados)` | Binario: `370400 B (sha256:1016af872e4d)`
- **Detalle:** TOT: se tocaba con opStatus todavía en TX y la función salía sin sonar; ahora suena al terminar la transmisión. BCL: la ruta PRIO_BEEP se rechazaba contra el audio de recepción; en FM ahora usa PRIO_PROMPT, que lo suspende 60 ms. En D-Star y M17 el BCL sigue mudo con audio abierto: suspender esa ruta corta el decodificador.
- **Archivos:** rtx.cpp, dm32uv_stubs.c
- **Verificación:** Leído en el código; 13/13 unitarias, C-SKY, QEMU 4/4. SIN PROBAR en el radio
- **Siguiente paso:** Con permiso de LW1EXU, instalar y probar pitidos, TOT y BCL

## PASO #031 | 2026-12-27 08:00:11 +0000 | v0.4.6+ | CODE — Primera revisión del código: 8 errores corregidos

- **Contexto:** `repo:claude/project-thread-bu91fg@f55004d (10 modificados)` | Binario: `370592 B (sha256:9c23be0fe3ec)`
- **Detalle:** M17: rxState pasaba a OFF con el PTT aunque TX estuviera bloqueado, y offState no volvía a RX. FM: sqlOpen seguía en true sin ruta de audio después de un TX rechazado. Satélites: una configuración nueva sintonizaba el VFO y el Doppler no corregía hasta moverse 250 Hz; la búsqueda sin resultado se repetía en cada tick con el mutex tomado (ahora cada 10 min); elevación en vivo; fecha y pulsación larga al volver a los TLE de fábrica. Doble escucha: applyChannelToStatus pisaba txDisable; ahora lo calcula siempre updateTxDisable(). Textos: confirmar sin escribir guardaba _.
- **Archivos:** rtx.cpp, OpMode_FM.cpp, OpMode_M17.cpp, sat_tracker.c/.h, ui.c, ui_sat.c, tests/unit/dm32uv_rtx_test.cpp
- **Verificación:** 14/14 pruebas unitarias; 5 de los 6 casos nuevos fallan con el código anterior. C-SKY compila (370 592 B). QEMU: teclas y modos pasan con los tiempos normales; arranque y ajustes pasan con los tiempos ampliados 2,5 veces (con los normales fallaron). SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso de LW1EXU, probar en el radio: PTT en M17 con canal ocupado, PTT fuera de banda en FM y cambio de potencia siguiendo un satélite. Falta revisar el códec M17, el micrófono y las pantallas de ui_main.c y ui_menu.c

## PASO #032 | 2026-12-27 08:12:17 +0000 | v0.4.6+ | CODE — D-Star TX: el BER del 2 % era un bit de paridad que faltaba

- **Contexto:** `repo:claude/project-thread-9w1dzp@c451cf3 (0 modificados)` | Binario: `369800 B (sha256:85b4e1417f5c)`
- **Detalle:** Registro de MMDVMHost de LW1EXU: el handy da 1,7 y 2,1 % de BER con -47 dBm y el IC-705 0,0 %, pero el texto del handy llega bien las 3 veces. El bit 69 del cuadro (primer bit de c2) es la paridad de c1 con la máscara; el codificador lo dejaba en 0 y MMDVM lo cuenta en 1 de 48 bits. Corregido en dstar_fec_encode. No cambia el audio. Sin explicar: por qué el IC-705 y el reflector no muestran el texto, que el hotspot recibe bien, y las letras cambiadas vistas una vez en el reflector.
- **Archivos:** dstar_fec.c, dm32uv_dsp_test.cpp
- **Verificación:** Con el FEC de MMDVMHost: la grabación del banco pasa de 1,12 % a 0,00 % de BER. 2444/2444 cuadros de un chip DVSI (en_GB.ambe) recodificados iguales. 13/13 pruebas unitarias, C-SKY compila. QEMU 4/4. SIN PROBAR en el radio.
- **Siguiente paso:** Instalar con permiso de LW1EXU y mirar el BER en el hotspot

## PASO #033 | 2026-12-27 07:58:17 -0300 | v0.4.7-dev | CODE — M17 reconstruido limpio sobre base mínima OpenRTX

- **Contexto:** `repo:m17-limpio@0fa9934 (14 modificados)` | Binario: `371520 B (sha256:0c156c9611f5)`
- **Detalle:** Bisección en hardware mostró M17 TX/RX directo OK en v0.3.0 y roto desde v0.4.6/prueba-conjunta. Causa raíz: streamType_t sin inicializar en el stack de rtx_thread (encType/encSubType/reserved con basura tras agrandar stack en v0.3.1/v0.4.0) y espera activa delayMs(1) en THREAD_PRIO_RT=3 esperando hd2mic_isRunning. Se limpia M17 a la base mínima OpenRTX: un único modulador FM-RAM RRC en DM-32UV (sin HW 4FSK ni hilo refill), sin polaridades/trim/rxAll/txTest en menú ni RTX, Settings->M17 reducido a 5 ítems estándar, streamType_t inicializado explícitamente, sleepFor(0,1) en vez de delayMs(1) y saneamiento de '_' en destino. Struct settings_t mantiene layout/tamaño exacto (192 B, EEPROM compatible).
- **Archivos:** OpMode_M17.cpp, Modulator_HRC7000.cpp, radio_DM32UV.cpp, CMakeLists.txt, settings.h, rtx.h, rtx.cpp, threads.c, ui_default.h, ui.c, ui_menu.c, dm32uv_dsp_test.cpp
- **Verificación:** Catch2 15/15 OK (incluye test LSF M17); C-SKY OK (371520 B, sha256 0c156c9611f5); QEMU 4/4 PASA (arranque/teclas/modos en correr-todo.sh y ajustes con script de main + DM32_LENTO=2, pad_conflict=0, heap libre 72632/77688 B); --revisar OK. SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso explícito de LW1EXU, cargar build_dm32uv/openrtx_dm32uv.bin en el DM-32UV y probar M17 directo (146.510 MHz) y hotspot WPSD (433.850/438.850 MHz) a 50 mW, además de FM y D-Star.

## PASO #034 | 2026-12-27 08:46:56 -0300 | v0.4.7-dev | CODE — M17 TX FM-RAM: corregir sobredesviación (devHz 1944->1200 en 0xF0A20) y orden M17 en banco

- **Contexto:** `repo:m17-limpio@d8be633 (7 modificados)` | Binario: `371864 B (sha256:f6c0af57aecc)`
- **Detalle:** Prueba contra hotspot WPSD (que sí recibe TYT M17 y D-Star del DM-32UV) mostró que DM-32UV M17 RX anda bien pero TX no entra al WPSD. Causa hallada en hrc7000_dm32.cpp: D-Star GMSK usa FM_DEV_COEF=0xF0A25 (12.5 kHz) + devHz=1200 (±1.2 kHz), mientras M17 FM-RAM usaba FM_DEV_COEF=0xF0A20 (25 kHz, 2x ganancia) + devHz=1944 (1.62x), saliendo pasado a ~±3.9 kHz en vez de ±2.4 kHz. Se fija baseDev=1200 sobre 0xF0A20 (±2.4 kHz exacto) y se agrega orden M17 [d=] [nar=] [inv=] al banco serie por cable en rtx.cpp (sin tocar menús ni EEPROM) para calibrar fino contra WPSD si hiciera falta.
- **Archivos:** hrc7000_dm32.h, hrc7000_dm32.cpp, radio_DM32UV.cpp, OpMode_M17.cpp, rtx.cpp
- **Verificación:** Catch2 15/15 OK; C-SKY OK (371864 B, sha256 f6c0af57aecc); QEMU 4/4 PASA (pad_conflict=0); --revisar OK. SIN PROBAR en el radio.
- **Siguiente paso:** Con permiso explícito de LW1EXU, cargar build_dm32uv/openrtx_dm32uv.bin y probar M17 TX contra el hotspot WPSD a 50 mW.

## PASO #035 | 2026-12-27 18:07:51 -0300 | v0.4.7-dev | TEST — M17 TX al hotspot: revisión de lo hecho y de la hipótesis de la desviación

- **Contexto:** `repo:m17-limpio@42d7bd3 (1 modificados)` | Binario: `371864 B (sha256:f6c0af57aecc)`
- **Detalle:** Corrige los pasos #033 y #034. (1) Con streamType_t en cero y sleepFor cargados (0c156c96), LW1EXU: recibe, pero no transmite; son arreglos válidos, no la causa. (2) La búsqueda por versiones no sirve en directo: se hizo contra un TYT que LW1EXU después vio que no recibía en ningún modo. Al hotspot no entró en ninguna versión con resultado informado (v0.3.0, v0.4.6, prueba-conjunta, m17-limpio); de la v0.3.2 no hubo resultado. (3) Simulación en la PC de la forma de onda del firmware contra un receptor de umbral fijo como el ADF7021 de los hotspots: con 3,9 kHz los sync salen exactos y hay cerca de 6 % de bits mal, o sea que se vería algo en el registro; por debajo de unos 2,2 kHz no sale ningún sync exacto y no se ve nada. El silencio se parece más a poca desviación que a exceso, y en ese caso bajar a 1200 empeora. Que 0xF0A20 duplique a 0xF0A25 nunca se midió, y el paso #033 del PR 9 ya mostró que RF_MOD_BIAS no escala en proporción. Falta saber si en M17 sale portadora.
- **Archivos:** docs/BITACORA.md
- **Verificación:** Solo PC: simulación propia con la tabla m17_rrc_pulse del firmware. El binario f6c0af57 del paso #034 no se cargó
- **Siguiente paso:** LW1EXU confirma si hay portadora en M17 y quién transmitió el registro de WPSD de las 8:41; después, una versión de medición con varios niveles
