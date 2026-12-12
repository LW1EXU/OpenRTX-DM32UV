# OpenRTX-DM32UV

Firmware **OpenRTX** para el **Baofeng DM-32UV** (SoC **HR_C7000 / CK803S** + transceiver **FD6818**) con soporte para **FM analógico + M17 + D-Star** (sin DMR), manteniendo la interfaz original de OpenRTX.

Base técnica: port de OpenRTX para Ailunce HD2 (HR_C7000 + Miosix v3, PR #609) combinado con drivers abiertos para FD6818 / calibración (MIT, RadioFoundry), vocoder Codec 2 3200 punto fijo (LGPL-2.1) y stack/vocoder D-Star AMBE 2400 punto fijo (GPL-3.0, DM32-nxdn-p25). 100% código abierto compatible con GPL-3.0.

## Estado actual — `v0.2.0-alpha.1`

- **Compilado, verificado en 3 niveles y flasheado en el DM-32UV** (`52/52` sectores desde `0xC000`, 209 KB de 976 KB, 112.5 KB de heap libre al arrancar).
- **Modos implementados:** FM (12.5/25 kHz, CTCSS/DCS, 1750 Hz), M17 (RX/TX 4FSK + Codec 2 3200 punto fijo) y D-Star DV (RX/TX GMSK + AMBE 2400 punto fijo).
- **Verificación:** 12/12 tests unitarios en Linux, pipeline DSP punto fijo (0/192 errores de símbolo M17) y 4/4 pruebas en `dm32uv-qemu` (`arranque`, `teclas`, `ajustes`, `modos`).
- **Siguiente etapa:** ajuste fino sobre pruebas reales en hardware (FM/M17/D-Star en aire).

Ver notas completas en [releases/v0.2.0-alpha.1/NOTAS.md](releases/v0.2.0-alpha.1/NOTAS.md).

## Estructura del repositorio

| Ruta | Contenido |
|---|---|
| `firmware/` | Submódulo: fork de OpenRTX con target `DM-32UV` (rama `all-in-fm-m17-dstar`) |
| `miosix-kernel/` | Submódulo: kernel Miosix v3 con placa `hrc7000_dm32uv` |
| `tools/` | Scripts de compilación, emulación PC/QEMU y flasheo seguro (Linux y Windows) |
| `tests/` | Suite automática de `dm32uv-qemu` y checklist de pruebas en hardware |
| `releases/` | Binarios verificados (`.bin`), `SHA256SUMS.txt`, capturas de QEMU y notas |
| `docs/` | Plan, arquitectura de hardware, decisiones, flujo de trabajo y guía de continuación |
| `respaldo-radio/` | Carpeta local para el respaldo de fábrica (**excluida de git por seguridad**) |

## Uso rápido (Linux / WSL2)

```bash
# Clonar completo con submódulos
git clone --recursive https://github.com/LW1EXU/OpenRTX-DM32UV.git
cd OpenRTX-DM32UV

# Nivel 1: emulador en PC y pruebas unitarias OpenRTX (12/12)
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
- **Potencia (`1W / 2.5W / 5W`):** tecla **`6`** dentro del Macro Menu.
- **Ajustes M17 / D-Star:** `Menu (Verde) → Settings → M17` / `D-Star`.

## Reglas de seguridad

- El flasheador escribe **solo desde `0xC000`**; el bootloader de Baofeng (`0x000000–0x00BFFF`) nunca se toca.
- La memoria de datos solo admite escritura dentro de `0xFE0000–0xFEFFFF`; la calibración de fábrica (`0xA7000`) es estrictamente solo lectura.
- Volver al firmware de fábrica en cualquier momento: `bash tools/instalar-dm32uv.sh --original` (requiere el respaldo local en `respaldo-radio/`).

## Documentación

- [Cómo continuar en otra PC](docs/CONTINUAR.md)
- [Registro de cambios](CHANGELOG.md)
- [Flujo de trabajo](docs/flujo-de-trabajo.md)
- [Mapa de hardware DM-32UV](docs/hardware.md)
- [Decisiones de diseño](docs/decisiones/)
- [Checklist en hardware real](tests/hardware/checklist.md)
