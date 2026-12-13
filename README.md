# OpenRTX-DM32UV

Firmware **OpenRTX** para el **Baofeng DM-32UV** (SoC **HR_C7000 / CK803S** + transceiver **FD6818** + GPS **ATGM336H**) en **un único repositorio autocontenido** con soporte para **FM analógico + M17 + D-Star** (más APRS sobre FM y recepción AM Banda Aérea 108–136 MHz; **sin DMR**), manteniendo la interfaz original de OpenRTX y licencia **GPL-3.0-or-later**.

Base técnica: port de OpenRTX para Ailunce HD2 (HR_C7000 + Miosix v3, PR #609) combinado con drivers abiertos para FD6818 / calibración de fábrica (MIT, RadioFoundry), vocoder Codec 2 3200 punto fijo (LGPL-2.1) y stack/vocoder D-Star AMBE 2400 punto fijo (GPL-3.0). 100% código abierto compatible con GPL-3.0.

## Estado actual — `v0.3.0` (iteración v4)

- **Monorepo unificado:** `firmware/`, `miosix-kernel/`, `tools/`, `tests/`, `docs/` y `releases/` viven en un único repositorio (`git clone` directo, sin submódulos).
- **Compilado, verificado en 3 niveles y flasheado en el DM-32UV:** **75/75 sectores** desde `0xC000`, **305 120 B** (~298 KB de 976 KB), **93 112 B** de heap libre al arrancar, `pad_conflict=0`.
- **Modos de radio:**
  - **FM analógico:** 12.5/25 kHz, CTCSS/DCS, tono 1750 Hz, DTMF, Dual Watch, **9 niveles calibrados de potencia (`50 mW, 100 mW, 250 mW, 500 mW, 1 W, 2.5 W, 5 W, 8 W, 10 W`)**, TOT, BCL, Key/Roger/Alert Beep.
  - **APRS sobre FM:** TX limpio por FD6818 Hardware Tone1 DDS con `TX Delay 0–1000 ms` + **SmartBeaconing**; RX Bell 202 por ruta I/Q directa `FD6818_MODE_DMR` → discriminador plano 8 kHz `HR_C7000` + diagnóstico en vivo `AF: L: F: E:` en `Menu → APRS`.
  - **D-Star DV (RX/TX):** AMBE 2400 punto fijo con AGC TX Q8 + PLC RX, control de reflectores en equipo (`RPT1`/`RPT2` col. 8).
  - **M17 (RX/TX):** motores seleccionables `FM-RAM` wideband RRC y `HW 4FSK`, polaridad independiente, RX `SoftDemod8k` + `SoftViterbi`, Codec 2 3200 punto fijo y menú de reflectores.
  - **GPS `ATGM336H`:** NMEA por UART1, hora RTC, **locator Maidenhead de 6 caracteres** (`Grid: GF05tj`) y alimentación a SmartBeaconing.
  - **AM Banda Aérea (108–136 MHz, solo RX):** `CONFIG_AM_RX=1` con AGC de 42 pasos, badge `AM AIR [RX]` y bloqueo estricto de TX fuera de bandas de radioaficionados.
- **Verificación:** **13/13** tests unitarios Catch2 en Linux, compilación C-SKY limpia (0 errores) y **4/4 PASA** en `dm32uv-qemu` (`arranque`, `teclas`, `ajustes`, `modos`).

Ver notas completas en [releases/v0.3.0/NOTAS.md](releases/v0.3.0/NOTAS.md) e historial completo de todas las versiones en [CHANGELOG.md](CHANGELOG.md).

## Estructura del repositorio

| Ruta | Contenido |
|---|---|
| `firmware/` | Código fuente OpenRTX con target `DM-32UV` (FM, M17, D-Star, APRS, GPS, AM Airband) |
| `miosix-kernel/` | Kernel Miosix v3 con soporte de placa `hrc7000_dm32uv` |
| `tools/` | Scripts de compilación, emulación PC/QEMU, flasheo seguro y bitácora (`registrar-paso.sh`) |
| `tests/` | Suite automática de `dm32uv-qemu` y checklist de pruebas en hardware |
| `releases/` | Binarios verificados (`.bin`), `SHA256SUMS.txt`, capturas de QEMU y notas |
| `docs/` | `ESTADO_ACTUAL.md`, `BITACORA.md`, planes, mapa de hardware y decisiones |
| `respaldo-radio/` | Carpeta local para el respaldo de fábrica (**excluida de git por seguridad**) |

## Uso rápido (Linux / WSL2)

```bash
# Clonar el repositorio único completo (sin submódulos)
git clone https://github.com/LW1EXU/OpenRTX-DM32UV.git
cd OpenRTX-DM32UV

# Nivel 1: emulador en PC y 13 pruebas unitarias Catch2
bash tools/emulador.sh pruebas

# Nivel 2: compilar binario del DM-32UV
bash tools/compilar-dm32uv.sh

# Nivel 3: correr toda la suite en dm32uv-qemu
bash tests/qemu/correr-todo.sh

# Control pre-flasheo (no toca el radio)
bash tools/instalar-dm32uv.sh --revisar

# Flashear por /dev/ttyUSB0 (radio apagado; encender sin teclas cuando lo pida)
bash tools/instalar-dm32uv.sh
```

## Operación básica en el handy

- **Cambiar de modo (`FM → M17 → DSTR → FM`):** mantener **SK1** (~1 s) para enganchar el Macro Menu, pulsar **`5`** y luego **SK1** corta para salir.
- **Potencia (`50 mW .. 10 W`):** tecla **`6`** dentro del Macro Menu o `Menu → Settings → Radio → Power`.
- **Dual Watch:** tecla **`0`** dentro del Macro Menu.
- **Reflectores (M17 / D-Star):** tecla **`#`** en pantalla principal o Macro Menu teclas `1`/`2`.
- **APRS / GPS / Radio / Info:** `Menu (Verde) → APRS / GPS / Settings / Info` (muestra `PA DAC`).

## Reglas de seguridad

- El flasheador escribe **solo desde `0xC000`**; el bootloader de Baofeng (`0x000000–0x00BFFF`) nunca se toca.
- La memoria de datos solo admite escritura dentro de `0xFE0000–0xFEFFFF`; la calibración de fábrica (`0xA7000`) es estrictamente solo lectura.
- Volver al firmware de fábrica en cualquier momento: `bash tools/instalar-dm32uv.sh --original` (requiere el respaldo local en `respaldo-radio/`).

## Documentación y continuidad

- [AGENTS.md — Reglas y protocolo de continuidad](AGENTS.md)
- [Estado actual vivo del proyecto](docs/ESTADO_ACTUAL.md)
- [Bitácora cronológica paso a paso](docs/BITACORA.md)
- [Registro de cambios por versión](CHANGELOG.md)
- [Cómo continuar en otra PC](docs/CONTINUAR.md)
- [Mapa de hardware DM-32UV](docs/hardware.md)
- [Decisiones de diseño](docs/decisiones/)
