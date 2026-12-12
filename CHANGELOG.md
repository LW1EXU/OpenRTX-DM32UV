# Registro de cambios

Formato: [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/). Versiones según
[docs/flujo-de-trabajo.md](docs/flujo-de-trabajo.md).

## [Sin publicar]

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
