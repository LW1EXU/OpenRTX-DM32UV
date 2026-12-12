# v0.2.0-alpha.1: FM + M17 + D-Star completo

Primera versión RF completa de OpenRTX para el Baofeng DM-32UV con **FM analógico, M17 (RX/TX) y D-Star DV (RX/TX)**, sin DMR, conservando la interfaz original de OpenRTX y con licencias 100% compatibles con GPL-3.0 (sin código propietario ni dependencias no comerciales).

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.2.0-alpha.1.bin`, 209 192 bytes (52 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `5c666f9a554f6d6bc2cf1969b2af8a25c1bfba8ab6ff3441cf4daacd40bbc975` |
| `firmware/` | `0bf9c17e` (rama `all-in-fm-m17-dstar`, etiqueta `v0.2.0-alpha.1`) |
| `miosix-kernel/` | `593d4d4a` (rama `main`, etiqueta `v0.1.0`) |
| Compilador | `csky-miosix-elf` 15.2.0 (`ck803se`, soft-float) |
| Memoria | 204 KB de programa de 976 KB; heap libre al arrancar 112 568 de 117 624 bytes |

## Qué incluye

- **RF FD6818 + Calibración de fábrica:** autodetección de revisión RF-A / RF-B (bloquea TX si el PLL no engancha), lectura **solo lectura** de calibración de fábrica en `0xA7000`, restricción de TX a bandas de radioaficionados (144–148 / 420–450 MHz) y guarda de 50 ms en PTT contra tráfico serie en UART0.
- **FM analógico (RX/TX):** 12.5 / 25 kHz, CTCSS/DCS, tono 1750 Hz, control de PA/LNA/DAC B y enrutamiento de audio del HR_C7000.
- **M17 (RX/TX):**
  - TX por modulador 4FSK por hardware del HR_C7000 (`WORK_MODE=0x02`, bancos de 36 bytes a 4800 sym/s, `RF_MOD_BIAS` escalado a ±2.4 kHz).
  - RX por captura AF discriminador a 8 kHz (IRQ 29) + softmodem 4FSK `air_softmodem`.
  - Vocoder **Codec 2 3200 punto fijo** (`LGPL-2.1`, sin FPU) + salida por FIFO de prompts del HR_C7000.
- **D-Star DV (RX/TX):**
  - TX GMSK polifásico por FM-RAM del HR_C7000 (`BT=0.45` RF-A / `BT=0.49` RF-B, ±1.2 kHz).
  - RX por captura AF a 8 kHz + softmodem binario GMSK + parser `dstar_stream`.
  - Vocoder **AMBE 2400 punto fijo** (`GPL-3.0`, sin blobs propietarios).
- **UI OpenRTX:**
  - Cambio de modo: mantener **SK1** (~1 s) para enganchar el Macro Menu, pulsar **`5`** (`FM → M17 → DSTR → FM`) y pulsar **SK1** corta para salir.
  - Submenú `Settings → D-Star` (`Callsign`, `URCALL`, `RPT1`, `RPT2`, `Suffix`, `TX Msg`) y pantalla principal de D-Star.

## Verificación

- **Nivel 1 (PC Linux + DSP):** `openrtx_linux` compilado, **12/12 tests unitarios OpenRTX OK** y test de pipeline DSP punto fijo OK (Codec 2 3200, AMBE 2400 y softmodem M17 con 0/192 errores de símbolo).
- **Nivel 2 (DM-32UV C-SKY):** 209 192 bytes, 112.5 KB de heap libre al arrancar, `instalar-dm32uv.sh --revisar` OK.
- **Nivel 3 (`dm32uv-qemu`):** 4/4 pruebas PASA (`arranque`, `teclas`, `ajustes`, `modos`), cero eventos raros del emulador, escritura restringida a `0xFE0000–0xFEFFFF` (`emulador-modos.png`, `emulador-teclas.png`).
- **Flasheo en hardware real:** 2026-12-12 19:45 por `/dev/ttyUSB0`, 52/52 sectores escritos desde `0xC000` y verificados idénticos al archivo (16 s). Bootloader intacto.

## Cómo instalar

Linux:
```bash
bash tools/instalar-dm32uv.sh releases/v0.2.0-alpha.1/openrtx-dm32uv-v0.2.0-alpha.1.bin
```

Windows (PowerShell):
```powershell
powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1 releases\v0.2.0-alpha.1\openrtx-dm32uv-v0.2.0-alpha.1.bin
```

Volver al firmware de fábrica: `--original` (Linux) o `-Original` (Windows).

## Próximos pasos (ajuste fino en hardware real)

Esta versión es `alpha.1`: arranca y está flasheada en el DM-32UV; los detalles observados en las pruebas reales al aire (audio/ganancias, desviación M17/D-Star, UI y comportamiento en campo) se irán ajustando en `v0.2.0-alpha.2` / `v0.2.0`.
