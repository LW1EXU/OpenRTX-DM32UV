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

## PASO #010 | 2026-12-13 14:32:27 -0300 | v5-diag | FLASH — Build de diagnostico APRS RX (DIAG_AFCAP) flasheada

- **Contexto:** `repo:main@ab66472 (7 modificados)` | Binario: `305112 B (sha256:dfc641c0e883)`
- **Detalle:** Banco host tools/banco-aprs: el demod APRS del firmware decodifica 100/100 en canal simulado (ruido FM, pre/de-enfasis, +-2% reloj, DC, nivel bajo) => falla en campo no es del algoritmo sino de la ruta HW. Build diag guarda 2 s de AF 8 kHz y la vuelca por UART0 al cerrar squelch; captura-af.py la recibe y analiza. Fix compilar-dm32uv.sh (cache CMake del repo viejo) + variante DIAG_AFCAP=1 + APP_BIN en probar-qemu.sh.
- **Archivos:** OpMode_FM.cpp, DM-32UV/CMakeLists.txt, tools/compilar-dm32uv.sh, tools/probar-qemu.sh, tools/banco-aprs/*
- **Verificación:** Catch2 13/13, C-SKY OK, QEMU 4/4 (normal y diag); flasheo 75/75 sha 8e94696a
- **Siguiente paso:** Capturar 2-3 paquetes APRS reales con captura-af.py y analizar

## PASO #011 | 2026-12-13 14:51:52 -0300 | v5-diag | TEST — APRS RX medido en campo con captura real + Plan v5 propuesto

- **Contexto:** `repo:main@ab66472 (10 modificados)` | Binario: `305112 B (sha256:dfc641c0e883)`
- **Detalle:** Diag v2 (disparo por flags HDLC) flasheada 75/75. Prueba controlada 10 balizas LU8DQ-7: firmware decodifico 18 paquetes en 3 min (balizas + digis), Last Heard OK => APRS RX funciona con senal fuerte. Banco: umbral ~6 dB SNR twist 0, ~8 dB con twist +7.5 dB real; BPF/AGC por tono/PLL2/fix 1 bit/8 slicers no mejoran. Hallazgos: perdida de ~13% de muestras en 3/30 capturas; tasa de muestreo medida no concluyente (sesgo del volcado). Plan v5 en docs/PLAN_V5.md.
- **Archivos:** docs/PLAN_V5.md, docs/ESTADO_ACTUAL.md, OpMode_FM.cpp (diag), tools/banco-aprs/{banco.c,demod2.c,demod2.h,compilar.sh,captura-af.py}
- **Verificación:** Catch2 13/13, C-SKY OK, QEMU 4/4; campo 18 paquetes decodificados
- **Siguiente paso:** Aprobacion de PLAN_V5.md por el usuario; luego A1 (build normal + contadores) A2 (tono 1 kHz) A3 (drops)

## PASO #012 | 2026-12-13 15:24:25 -0300 | v5-diag3 | CODE+CAMPO — Banco digital M17/D-Star + fix TX D-Star RF-A + tasa real 8000 Hz + causa entrecortado RX D-Star

- **Contexto:** `repo:main@bbf7b92 (15 modificados)` | Binario: `305240 B (sha256:88890c6c893e)`
- **Detalle:** Banco firmware/tests/bench/banco_digital.cpp (tools/banco-digital/correr.sh): TX referencia vs TX handy, canal FM complejo 48 kHz (C/N, offset, reloj, FI), RX reales del firmware; vocoder AMBE y ojo TX. Hallazgos: (1) tabla gmsk_pulse_bt45 de RF-A con BT efectivo ~0.3, ojo 29% -> D-Star TX grave/robotico/entrecortado y ~4 dB menos: reemplazada por bt50 (ojo 83%); campo con diag v3: TX D-Star 'muy bien', 0 vaciados de cola. (2) Tasa de muestreo real medida por linea de simbolos M17/D-Star: 8000.0 Hz (-2..-10 ppm); el 8190 era artefacto. (3) Banco decodifica capturas reales: M17 36/36 (LU8DQ), D-Star 29/29, 74/74, 49/49 con mensaje. (4) RX D-Star perdia 1 media pagina (32 ms) cada ~2 s: AMBE+salida de audio bloquean el hilo; ring 1024->4096 y drenaje de hasta 8x256 por vuelta. (5) RX D-Star 'tapado': post-filtro [1,6,1]/8 era pasabajos -4.8 dB a 3 kHz; cambiado a [-1,10,-1]/8 (+3.1 dB a 3 kHz). (6) M17 RX: FI +/-6.25k ganaria 2-3 dB en banco (pendiente prueba campo).
- **Archivos:** hrc7000_dm32.cpp/.h, afcap_diag.cpp/.h, Demodulator_HRC7000.cpp, OpMode_DSTAR.cpp, OpMode_FM.cpp, DM-32UV/CMakeLists.txt, meson.build, tests/bench/banco_digital.cpp, tools/banco-digital/correr.sh, tools/banco-aprs/captura-af.py
- **Verificación:** Catch2 13/13, C-SKY OK (normal 305240 B, diag 306496 B), QEMU 4/4 ambas, heap 86968 B; campo diag v3
- **Siguiente paso:** Flashear diag v4 (sha 45210203) y verificar descartes=0 en RX D-Star y sonido sin 'tupper'

## PASO #013 | 2026-12-13 16:29:00 -0300 | v5-diag5 | CODE — RX D-Star: cola anti-jitter + sin recorte; APRS TX por FM-RAM a 3 kHz (A/B con DDS)

- **Contexto:** `repo:main@347696a (3 modificados)` | Binario: `309632 B (sha256:8a4616d04d0b)`
- **Detalle:** (1) RX D-Star: el audio se decodificaba directo al doble buffer de 2x20 ms del parlante y bloqueaba el hilo de RX; con bloques AF de 32 ms una trama tardia hacia que el anillo repitiera 20 ms viejos (entrecortado/robotico). Ahora onVoice solo encola (16 tramas, cota de retraso 8) y un hilo reproductor (4 KB, prio HIGH) arranca con 3 tramas (60 ms > jitter max 32 ms) y oculta faltantes con repeticion MBE (max 80 ms). (2) Capturas reales decodificadas a WAV: el sintetizador recortaba duro en 32767 (0.1-0.6% de muestras); RX_HEADROOM 0.5->1.5 (9 dB) + makeup x2 con limitador suave en OpMode_DSTAR: 0% recorte, nivel -1 dB. (3) APRS TX: nuevo motor FM-RAM (AFSK por software, fase continua, seno interpolado, +/-3.0 kHz, FD6818 en modo DMR; el zumbido de v2 era el FD6818 en modo FM). Banco banco_tx.c: la desviacion domina (1.5 kHz necesita ~5 dB mas que 3 kHz; pre-enfasis empeora). Menu APRS -> TX Engine FM-RAM/DDS (bit aprs_tx_engine en lugar de _dm32_res, sin cambio de tamano). (4) QEMU: test de perilla intermitente (perilla analogica segun usuario, no es bug del firmware).
- **Archivos:** OpMode_DSTAR.cpp, ambe2400.c, radio_DM32UV.cpp, rtx.cpp, aprs.c/.h, settings.h, ui.c, ui_menu.c, ui_default.h, tests/bench/banco_digital.cpp, tools/banco-aprs/banco_tx.c
- **Verificación:** Catch2 13/13, C-SKY OK (normal 309632 B, diag 310912 B), QEMU pendiente final
- **Siguiente paso:** Flashear (con confirmacion) y probar: RX D-Star con otro equipo; APRS TX FM-RAM vs DDS decodificado por el otro equipo

## PASO #014 | 2026-12-13 16:59:43 -0300 | v6 | PLAN — Plan v6 aprobado: estabilidad primero (Fase 0A revision completa del codigo)

- **Contexto:** `repo:main@f847bce (2 modificados)` | Binario: `309632 B (sha256:a44038fdb948)`
- **Detalle:** Usuario reporta teclas que no responden/se acumulan, D-Star trabado recibiendo, APRS TX irregular. Plan v6 en docs/PLAN_V6.md. Nota: flasheo v5 informo fallo pero habia escrito 74/76 sectores; el reintento verifico 76/76 (sha 97843261).
- **Archivos:** docs/PLAN_V6.md
- **Verificación:** aprobado por usuario
- **Siguiente paso:** Fase 0A: revision completa del codigo compilado para DM-32UV -> docs/REVISION_V6.md

## PASO #015 | 2026-12-13 17:12:46 -0300 | v6-dev | arreglo — Fase 0A: primeros arreglos de estabilidad (UI y RX pegado)

- **Contexto:** `repo:main@790016c (0 modificados)` | Binario: `311600 B (sha256:b21cbac045fa)`
- **Detalle:** Diag: la UART ahora la maneja un hilo de prioridad 0 (el volcado congelaba UI y radio ~2,8 s) y se agrega el monitor SYS. rtx: dstarOk/lsfOk se limpian al cambiar de modo (quedaban pegados: dual watch retenido, BCL, indicador de RX). UI: cola de eventos con mutex, hasta 8 eventos por vuelta y eventos de estado fusionados.
- **Archivos:** afcap_diag.cpp, core/sysdiag.h, threads.c, rtx.cpp, ui.c, captura-af.py, docs/REVISION_V6.md
- **Verificación:** Catch2 13/13; build normal, diag y Linux OK; QEMU 4/4 en normal y diag. Sin flashear.
- **Siguiente paso:** Seguir con la revisión (NVM, Miosix de la placa, M17, APRS); medir en el equipo con SYS cuando el usuario lo autorice.

## PASO #016 | 2026-12-13 17:20:35 -0300 | v6-dev | falla — Diag v6 colgó el equipo al arrancar; vuelta a v0.3.0

- **Contexto:** `repo:main@32fb550 (1 modificados)` | Binario: `311600 B (sha256:b21cbac045fa)`
- **Detalle:** La diag v6 (7b46a84d, con monitor SYS: hilo escritor y hilo de medición en prioridad 0) dejó el equipo sin teclas ni apagado y sin ninguna línea por UART; en QEMU andaba. Se regrabó la v0.3.0 publicada (4b3f37cb), 75/75 verificados. Nuevo método pedido por el usuario: partir de v0.3.0 y agregar las mejoras de a una, solo builds normales.
- **Archivos:** releases/v0.3.0/openrtx-dm32uv-v0.3.0.bin
- **Verificación:** flasheo 75/75 sectores iguales; prueba de uso pendiente del usuario
- **Siguiente paso:** Rama desde v0.3.0; paso 1: fix TX D-Star bt50.
