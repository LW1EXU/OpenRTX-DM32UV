# Registro de cambios

Formato: [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/). Versiones según
[docs/desarrollo/publicar.md](docs/desarrollo/publicar.md).

## [Sin publicar]

### Cambiado (falta probarlo en el radio)

- **D-Star, voz al recibir:** suena más natural (PESQ 2,88 contra 2,54 en la PC) y la voz fuerte ya no se recorta.
- **D-Star, señales débiles:** un filtro antes de decidir cada bit. En una simulación equivale a unos 2 dB más de señal.
- **D-Star, PTT:** un toque muy corto del PTT podía dejar el receptor apagado hasta la siguiente transmisión.

### Corregido

- **APRS, `SmartBcn`:** sigue el algoritmo SmartBeaconing: el intervalo se acorta con la velocidad (de 3 min a 45 s) y un
  cambio de rumbo manda una baliza a los 3 s, con 15 s como mínimo entre balizas. Además manda una al detenerse por más
  de un minuto. Detenido, una cada 15 min.
- **APRS, `SmartBcn` sin GPS:** el menú muestra `No GPS` y mientras tanto se usa `Interval`. Antes no transmitía nada.
- **GPS:** al apagarlo, o a los 10 s sin datos del módulo, la posición deja de ser válida. Antes APRS seguía mandando la
  última como si fuera actual.
- **GPS:** el rumbo se lee también de la trama RMC, y al frenar se conserva el último en lugar de pasar a 0.

### Agregado

- **D-Star, pitido al terminar cada señal recibida**, con las reglas del `Standby Beep` de los Icom: normal para las
  llamadas generales, agudo o alarma si la señal viene a tu indicativo, como la respuesta de un hotspot. Se elige en
  `Settings → D-STAR → Stby Beep`. Falta probarlo en el radio.

### Agregado

- **D-Star, `RPT1` y `RPT2`:** `#` lleva directo al lugar del módulo, y los espacios se ven como `_` mientras se escribe.

### Corregido

- **D-Star, BER al transmitir:** cada cuadro de voz lleva ahora el bit de paridad que faltaba. El hotspot lo contaba como
  error en cerca de la mitad de los cuadros o más, hasta un 2,1 % de BER, aun con señal perfecta.
- **D-Star, `RPT1` y `RPT2`:** el módulo queda siempre en el octavo lugar, con uno o dos espacios. Antes `LW1EXU  B`, con
  dos, no entraba.
- **D-Star, campos vacíos:** confirmar un campo sin escribir guardaba un `_`. En `RPT2` o `URCALL` eso hacía que el hotspot
  recibiera al radio sin pasarlo al reflector. Los `_` ya guardados se limpian al prender.
- **D-Star, reflectores:** un comando elegido y no transmitido antes de apagar ya no queda fijo en `URCALL`.
- **D-Star, menú:** si se carga un solo `RPT`, el otro dice `Auto`, que es lo que se transmite, y no `DIRECT`.

### Corregido

- **Avisos sonoros de `TOT` y `BCL`:** no sonaban nunca. El de `TOT` suena al cortarse la transmisión y el de `BCL`, por ahora,
  solo en FM. Falta probarlos en el radio.

### Corregido

- **M17:** el receptor quedaba apagado al apretar el PTT con la transmisión bloqueada (canal ocupado, tiempo máximo, un
  menú abierto) o al soltarlo enseguida.
- **FM:** después de apretar el PTT en una frecuencia donde no se puede transmitir, el audio quedaba mudo hasta que se
  cerraba el squelch.
- **Satélites:** al cambiar la potencia durante el seguimiento, el receptor se iba a la frecuencia del VFO.
- **Satélites:** la lista muestra la elevación actual de los que están pasando, y ya no se repite la búsqueda completa
  dos veces por segundo cuando no hay pases en 48 horas.
- **Doble escucha:** el PTT podía transmitir un instante dentro de un menú, o en un VFO de solo recepción.
- **Textos:** confirmar un campo sin escribir nada guardaba `_`, también como indicativo.

### Cambiado

- **Satélites:** volver a los datos orbitales de fábrica pide mantener apretada la tecla verde, y ahora muestra bien su
  fecha.

## [0.4.6] - 2026-12-27

Versión estable, probada en el radio de LW1EXU en D-Star.

### Corregido

- **D-Star, audio al transmitir y al recibir:** la voz sigue las reglas del chip de los radios comerciales en tono,
  armónicos, predicción y ganancia. Las de mbelib son otras. Constantes medidas por VA3BPF (OpenDMR) en un IC-705.

## [0.4.5] - 2026-12-27

Versión estable: el mismo binario que la 0.4.5-alpha.1, ya probado en el radio de LW1EXU en FM y D-Star.

## [0.4.5-alpha.1] - 2026-12-25

Versión de prueba de la 0.4.5.

### Proyecto

- README, guía de instalación, manual de uso y guía de publicación nuevos. Documentación técnica en `docs/desarrollo/` y
  documentos viejos en `docs/historial/`.
- `tools/respaldar.py`: respaldo del radio antes de instalar. Hasta ahora el instalador solo aceptaba el respaldo del
  radio de LW1EXU, así que nadie más podía usarlo.
- `tools/publicar-release.sh`: publica una versión preparada en `releases/`.
- `LICENSE` en la raíz (GPL-3.0).

### Agregado

- `tests/dstar/`: banco de pruebas del audio D-Star en la PC, y `grabar-mic.py` para grabar el micrófono del radio por el
  cable.

### Corregido

- **D-Star, audio al transmitir:** codificador de voz nuevo. En las pruebas en la PC la voz
  sale mucho más clara que con la v0.4.4 (PESQ 2,98 contra 2,16). Ya no se cortan las palabras en las pausas y el
  micrófono arranca sin golpe.
- **D-Star, voz tapada en otros equipos:** ahora se realzan los agudos antes de codificar,
  como hace un IC-705, y las vocales salen con menos ruido.
- `tools/instalar-dm32uv.ps1` fallaba al buscar la última versión por el nombre `v0.2.0-alpha.1`. Ahora saltea las
  versiones de prueba: para instalar una hay que indicarla con `-Firmware`.
- Rutas fijas de otras PC en `AGENTS.md` y en los scripts de compilación.

## [0.4.4] - 2026-12-25

### Corregido

- **D-Star, audio al transmitir:** ganancia del vocoder calibrada (antes saturaba y sonaba metálico), mejor detección de
  voz y de tono, y pausas sin cortes.
- **Micrófono:** se conservan los graves de la voz y la ganancia se ajusta sola según el nivel.

## [0.4.3] - 2026-12-25

### Corregido

- **Satélites:** las pequeñas variaciones del GPS ya no obligan a recalcular los pases. La posición se actualiza cada 25
  minutos, o a mano con `*`.

## [0.4.2] - 2026-12-25

### Cambiado

- **Satélites:** el menú abre al instante. Los pases se calculan una vez y se guardan, con un cálculo unas 10 veces más
  rápido.

## [0.4.1] - 2026-12-25

### Corregido

- **Satélites:** error en el cálculo de órbitas y pases que se podían saltear.

### Agregado

- Lista ordenada por próximo pase, a 48 horas, con cuenta regresiva.
- Datos orbitales reales de CelesTrak precargados.

## [0.4.0] - 2026-12-25

### Agregado

- **Satélites** (`Menu → Satellites`): pases, radar, corrección Doppler, subtono y baliza APRS por la ISS.
- `tools/satelites-keps.py`: carga por cable los datos orbitales, la hora y la ubicación.

### Cambiado

- **D-Star** reescrito por completo bajo GPL-3.0, con el vocoder en su propio hilo.

## [0.3.2] - 2026-12-24

### Corregido

- El transceptor podía quedar dormido al salir del ahorro de energía.
- Al cambiar de modo durante una llamada quedaban trabados la doble escucha y el indicador de recepción.
- Teclas perdidas y saltos del cursor en los menús.

### Agregado

- Cambio de frecuencia sin cortes, base de la corrección Doppler.

## [0.3.1] - 2026-12-13

### Corregido

- **APRS TX:** nivel del tono de 66 a 32. Con demasiada desviación, los receptores de filtro angosto decodificaban
  alrededor de 3 de cada 20 balizas.

### Agregado

- Modo banco por cable para pruebas de APRS. Detalle en `releases/v0.3.1/NOTAS.md`.

## [0.3.0] - 2026-12-13 (iteración v4 — monorepo unificado)

Consolidación completa de los 3 repositorios (`OpenRTX-DM32UV`, `firmware` y `miosix-kernel`) en **un único repositorio** (sin submódulos) + mejoras mayores en APRS RX/TX, potencias calibradas de `50 mW` a `10 W`, seguridad de transmisión, GPS Maidenhead y recepción AM Banda Aérea.

Verificado en los 3 niveles (**13/13** tests Catch2, binario C-SKY **305 120 B**, **4/4 PASA** en `dm32uv-qemu` con `pad_conflict=0` y `93 112 B` de heap libre) y flasheado en el Baofeng DM-32UV por `/dev/ttyUSB0` (**75/75** sectores verificados, `SHA-256: 4b3f37cbed70aa10...`). Detalle en `releases/v0.3.0/NOTAS.md`.

### Agregado

- **Monorepo único:** `firmware/` y `miosix-kernel/` integrados directamente dentro de `OpenRTX-DM32UV` (se elimina `.gitmodules`; basta un simple `git clone`).
- **APRS RX por ruta I/Q directa (Bloque A1):** en FM con APRS habilitado, el FD6818 opera en `FD6818_MODE_DMR` (ruta I/Q directa hacia el ADC RF del HR_C7000) extrayendo audio plano de discriminador a 8 kHz (`MODEM_FM_RX_AUDIO`, `FM_BANDWIDTH=0x00`), audio al parlante vía DAC interno (`SPK_SOURCE=0`, `AUDIO_CONTROL_FM_PLAY`), bloqueo de `rxSleep` mientras APRS está activo y diagnóstico en vivo `AF: <muestras> L:<nivelAC> F:<flags> E:<err>` en `Menu → APRS`.
- **APRS TX Delay hasta `1000 ms` + SmartBeaconing (Bloques A2 y B3):** ampliado `APRS_TX_DELAY_MAX_MS` de `500 ms` a `1000 ms` (`nrziBuf[640]`, hasta 5120 bits) y baliza adaptativa automática por velocidad/rumbo (`Settings → APRS → SmartBeacon`).
- **9 niveles calibrados de potencia (`50 mW` a `10 W`, Bloque A3):** `50 mW, 100 mW, 250 mW, 500 mW, 1 W, 2.5 W, 5 W, 8 W, 10 W` usando la calibración de fábrica (`bf_cal_power` + `bf_cal_power_level(0..8)`), selector en Macro tecla `6` y `Settings → Radio → Power`, más lectura `PA DAC` en `Menu → Info`.
- **TOT y BCL en FM, M17 y D-Star (Bloque B1):** Time-Out Timer (`Off / 30s / 60s / 120s / 180s / 300s`, default `180s`) y Busy Channel Lockout con banner rojo (`TOT TIMEOUT` / `BUSY LOCKOUT`) y tono de alerta 600 Hz.
- **Key Beep, Roger Beep y Alert Beep (Bloque B2):** generación por bloques FIFO de 16 muestras respetando `AUDIO_CONTROL_FM_PLAY` y `codec_running()`.
- **GPS Locator Maidenhead 6 caracteres (Bloque B3):** cálculo y visualización en vivo (`Grid: GF05tj`) en `Menu → GPS`.
- **AM Banda Aérea 108–136 MHz, solo RX (Bloque C1):** `CONFIG_AM_RX=1` activo en `fd6818` con AGC de 42 pasos (`-93..0 dB`) y `FD6818_BW_AM`, `vhf_minFreq = 108`, badge verde `AM AIR [RX]`, `Settings → Radio → AM Airband` (`Auto / FM / AM`) y bloqueo estricto de TX fuera de bandas de radioaficionados.
- **Infraestructura de continuidad paso a paso:** `AGENTS.md`, `docs/ESTADO_ACTUAL.md`, `docs/BITACORA.md`, `docs/PLAN_V4.md` y script `tools/registrar-paso.sh`.

## [0.2.0-alpha.4] - 2026-12-13 (iteración v3 — estabilidad RTOS + APRS DDS + M17 SoftViterbi)

Flasheado en el DM-32UV por `/dev/ttyUSB0` (`74/74` sectores verificados, `299 960 B`, `SHA-256: 7940e523b5063def...`, 13/13 Catch2, 4/4 QEMU).

### Corregido

- **Auditoría integral de estabilidad RTOS (12 bugs críticos de cuelgues y apagado):**
  - Sincronización de shadow `AUDIO_CONTROL` + timeout 100 ms en `hd2mic_sync` (`inputStream_HD2.cpp`).
  - Eliminación de race condition en `codec_stop()` / `pthread_join()`.
  - Aumento de `RTX_THREAD_STKSIZE` de 4 KB a **8 KB** y buffers pesados fuera del stack.
  - Timeouts explícitos en FM-RAM y FIFO de prompts; mutex en `audio_path.cpp`.
  - Guardas de rechazo de TX y filtro de BREAK `0x00` en UART0 dentro de `platform_getPttStatus()`.
  - Apagado *lock-free* desde `main_thread` para garantizar respuesta inmediata de la perilla de encendido.
- **APRS TX limpio sin zumbido:** transmisión Bell 202 directa por hardware DDS Tone1 del FD6818 (`0x70`/`0x71`, micrófono silenciado con `0x30=0xC3FA`) temporizada sobre el reloj de 64 bits de Miosix a 1200 baudios exactos.
- **M17 RX:** nuevo `SoftDemod8k` + `SoftViterbi` (`uint32_t`), `PROMPT_CHUNK=16`, jitter buffer 16, ancho IF `bw_fm_25k`.
- **D-Star reflectores:** asignación correcta de `RPT1`/`RPT2` columna 8, `DSTAR_FLAG_REPEATER` y preámbulo de 120 ms.

## [0.2.0-alpha.3] - 2026-12-13 (iteración v2 — APRS UI + M17 FM-RAM + D-Star AMBE AGC/PLC)

Flasheado en el DM-32UV por `/dev/ttyUSB0` (`SHA-256: b051d1c5e6d24810...`).

### Agregado y corregido

- **APRS:** control `TX Delay` `0–500 ms` y pantalla `Menu → APRS` (APRS Last Heard) integrada en la UI nativa de OpenRTX.
- **M17 TX:** motor FM-RAM polifásico RRC wideband (IRQ 29) seleccionable junto al motor HW 4FSK + control independiente de polaridad TX/RX y trim de desviación.
- **D-Star AMBE 2400:** optimización del vocoder punto fijo con AGC TX en Q8 y PLC (Packet Loss Concealment) en RX.
- **UI:** corrección de la línea marcadora de volumen en la barra inferior y despertar de pantalla al girar perilla de volumen.

## [0.2.0-alpha.2] - 2026-12-13 (iteración v1 — UI 240×320 + Dual Watch + Reflectores + GPS/APRS)

Flasheado en el DM-32UV por `/dev/ttyUSB0` (`SHA-256: f92dda1fca406324...`).

### Agregado y corregido

- **FM RX:** corrección del LED verde de recepción permanentemente encendido en FM (ahora responde al squelch real).
- **UI 240×320 adaptada al DM-32UV:** tipografía y menús redimensionados para lectura cómoda, S-Meter y barra de volumen/squelch reubicados en la parte inferior con escala visible, y despertar de pantalla con perilla.
- **Dual Watch:** alternancia automática VFO A / VFO B desde tecla `0` en Macro Menu con tarjetas dobles en pantalla.
- **Reflectores M17 y D-Star:** pantallas interactivas dedicadas para enlazar/desenlazar reflectores directamente desde el equipo (`[#] Reflector`).
- **GPS (`ATGM336H`) y APRS inicial:** driver UART1 + pin `PTB12` active-low, pantalla `Menu → GPS` y soporte base de APRS sobre FM.

## [0.2.0-alpha.1] - 2026-12-12

Primera versión RF completa con **FM + M17 + D-Star** (sin DMR), interfaz OpenRTX original y 100% código abierto compatible con GPL-3.0.

Verificado en los 3 niveles (12/12 tests unitarios Linux, pipeline DSP punto fijo OK, 4/4 pruebas en `dm32uv-qemu`) y flasheado en el DM-32UV por `/dev/ttyUSB0` (52/52 sectores verificados, 209 192 bytes, 112.5 KB de heap libre al arrancar). Detalle en `releases/v0.2.0-alpha.1/NOTAS.md`.

Commits: `firmware` `0bf9c17e` (rama `all-in-fm-m17-dstar`, etiqueta `v0.2.0-alpha.1`), `miosix-kernel` `593d4d4a` (etiqueta `v0.1.0`).

### Agregado

- `firmware/`:
  - Merge de OpenRTX PR #609 (`fsk4Hrc7000`, `Modulator_HRC7000`, `inputStream_HD2`, prioridades Miosix v3).
  - Transceiver **FD6818** (MIT RadioFoundry) con autodetección RF-A/RF-B y parser solo-lectura de calibración de fábrica en `0xA7000` (`baofeng_cal`).
  - Driver de baseband y audio **HR_C7000** (`hrc7000_dm32`, `radio_DM32UV`, `audio_DM32UV`, `outputStream_DM32UV` por FIFO de prompts) con FM analógico (12.5/25 kHz, CTCSS/DCS, 1750 Hz), captura discriminador a 8 kHz (IRQ 29) y protección de PTT por tráfico UART0 (50 ms).
  - **M17 RX/TX:** TX hardware 4FSK (±2.4 kHz), RX softmodem 4FSK a 8 kHz (`Demodulator_HRC7000` + `air_softmodem`) y vocoder **Codec 2 3200 punto fijo** (`LGPL-2.1`, sin FPU).
  - **D-Star DV RX/TX:** `OpMode_DSTAR`, TX GMSK polifásico por FM-RAM (`BT=0.45` RF-A / `BT=0.49` RF-B, ±1.2 kHz), RX softmodem GMSK + `dstar_stream` y vocoder **AMBE 2400 punto fijo** (`GPL-3.0`).
  - UI OpenRTX: ciclo de modos `FM → M17 → DSTR → FM` en Macro Menu tecla `5`, pantalla principal de D-Star y submenú `Settings → D-Star`.
- `tools/instalar-dm32uv.sh`: instalador y verificador nativo para Linux (`/dev/ttyUSB*`).
- `tests/qemu/modos.sh`: prueba de nivel 3 que ejercita `FM → M17 → DSTR → FM` y menús en `dm32uv-qemu`.
- `docs/CONTINUAR.md`: guía para clonar y continuar el desarrollo en otra PC.

### Corregido

- `tests/qemu/comun.sh`: soporte de rutas con espacios en las pruebas de QEMU.
- `tools/emulador.sh`: ejecuta solo la suite `--suite OpenRTX` para correr pruebas unitarias rápido en Linux nativo.

## [0.1.0] - 2026-12-12

Fase 1 (arranque) cerrada. Sin RF: nada recibe ni transmite.

Verificado en el radio: flasheo por COM4 (31 sectores, comparados), arranca, colores bien (el panel es RGB), la
perilla sube la frecuencia a la derecha, los ajustes siguen después de apagar y prender, la perilla de encendido apaga
del todo. Detalle en `releases/v0.1.0/NOTAS.md`.

Commits: `firmware` `ed7beb3a`, `miosix-kernel` `593d4d4a` (los dos con la etiqueta `v0.1.0`).

### Agregado

- `firmware/`: objetivo `DM-32UV` (rama `fase-1-arranque`, pasada a `main`), compilado con miosix en la placa `hrc7000_dm32uv`:
  - Pantalla ST7789V 240x320 por el controlador i8080 del HR_C7000; solo se mandan las filas que cambiaron.
  - Teclado 5x4 con SK1/SK2, perilla por interrupción (un paso por clic), luz de fondo por PWM y luz del teclado.
  - LED, batería (ADC canal 2), reloj interno.
  - Ajustes y VFO guardados en la memoria de datos, en `0xFE0000`–`0xFEFFFF` (EEPROM emulada de OpenRTX); el driver
    rechaza escribir fuera de esa ventana. Driver nuevo del SPI del HR_C7000.
  - Créditos de RadioFoundry (MIT) en `platform/targets/DM-32UV/CREDITS.md`.
- `miosix-kernel/`: placa `hrc7000_dm32uv` (rama `fase-1-arranque`).
- Emulador dm32uv-qemu (`tools/armar-qemu.sh`) y pruebas de nivel 3 en `tests/qemu/`: arranque, teclas y perilla,
  ajustes guardados (con el respaldo real de la memoria de datos, en copias).
- `tools/compilar-dm32uv.sh`, `tools/probar-qemu.sh`, `tools/pantalla-png.py`.
- Instalador: `tools/instalar-dm32uv.ps1` y `tools/flashear.py`, con el lector de OpenDMR en `tools/externas/opendmr/`.
  Busca solo el COM del cable CH340 y, si no está enchufado, lo espera.
  Controla el respaldo y el firmware antes de escribir; `-Original` vuelve al firmware de fábrica.

## [0.0.0] - 2026-12-12

Fase 0 cerrada. No hay firmware para flashear todavía.

Verificado:

- OpenRTX compila y corre en la PC (`tools/emulador.sh`); pruebas automáticas 27 de 27.
- El compilador `csky-miosix-elf` 15.2.0 (C y C++) compila el port del HD2 con miosix: 138 KB de programa.

Commits: `firmware` `0a4ad08b` (upstream/Ailunce-HD2), `miosix-kernel` `64dec8d1` (upstream/hd2-miosix-port).

### Agregado

- Estructura del proyecto, plan, flujo de trabajo, decisiones 0001–0005 y lista de chequeo.
- Entorno en WSL2 + Ubuntu 26.04 con su disco en `E:\Boludeces de Vahnovan\wsl-ubuntu`.
- Scripts: `instalar-dependencias.sh`, `armar-compilador.sh`, `radio-tool.sh`, `emulador.sh`, `compilar-hd2.sh`.
- `firmware/`: clon de OpenRTX (remoto `upstream`).
- `miosix-kernel/`: miosix para el HR_C7000, rama `hd2-miosix-port` de fenfir.
- Referencias: RadioFoundry (`b4c6d8b`), dm32uv-qemu (`6c1cbe1`).
- Respaldo de fábrica del radio, verificado.

### Cambiado

- Base del firmware: el port de OpenRTX al Ailunce HD2 en vez de `master` solo, y miosix en vez de FreeRTOS
  (decisión 0005, reemplaza a la 0002).
- El proyecto pasó de OneDrive a `E:\Boludeces de Vahnovan`, todo local.
