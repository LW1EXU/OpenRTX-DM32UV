# Registro de cambios

Formato: [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/). Versiones según
[docs/flujo-de-trabajo.md](docs/flujo-de-trabajo.md).

## [Sin publicar]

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
