# Registro de cambios

Formato: [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/). Versiones según
[docs/flujo-de-trabajo.md](docs/flujo-de-trabajo.md).

## [Sin publicar]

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
