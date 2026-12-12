#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Equivalente nativo Linux de instalar-dm32uv.ps1: controla respaldo y binario,
# detecta /dev/ttyUSB* y llama a tools/flashear.py.
# Nunca toca el bootloader (< 0xC000) ni la memoria de datos.
#
# Uso:
#   bash tools/instalar-dm32uv.sh --revisar [firmware.bin]
#   bash tools/instalar-dm32uv.sh [firmware.bin] [/dev/ttyUSB0]
#   bash tools/instalar-dm32uv.sh --original [/dev/ttyUSB0]
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HERRAMIENTAS="$(cd "$PROYECTO/.." && pwd)/herramientas"
if [ -d "$HERRAMIENTAS/pydeps" ]; then
    export PYTHONPATH="$HERRAMIENTAS/pydeps:${PYTHONPATH:-}"
fi

REVISAR=0
ORIGINAL=0
FIRMWARE=""
PUERTO=""

while [ $# -gt 0 ]; do
    case "$1" in
        --revisar|-Revisar) REVISAR=1 ;;
        --original|-Original) ORIGINAL=1 ;;
        /dev/tty*) PUERTO="$1" ;;
        *) FIRMWARE="$1" ;;
    esac
    shift
done

if [ -z "$FIRMWARE" ] && [ "$ORIGINAL" -eq 0 ]; then
    FIRMWARE="$PROYECTO/build_dm32uv/openrtx_dm32uv.bin"
fi

echo "== Controlando huellas del respaldo de fábrica =="
(cd "$PROYECTO/respaldo-radio" && sha256sum -c SHA256SUMS.txt)

if [ "$REVISAR" -eq 1 ]; then
    if [ "$ORIGINAL" -eq 1 ]; then
        python3 "$PROYECTO/tools/flashear.py" --revisar --original
    else
        python3 "$PROYECTO/tools/flashear.py" --revisar "$FIRMWARE"
    fi
    exit 0
fi

if [ -z "$PUERTO" ]; then
    for cand in /dev/ttyUSB0 /dev/ttyUSB1 /dev/ttyACM0; do
        if [ -e "$cand" ]; then
            PUERTO="$cand"
            break
        fi
    done
fi

if [ -z "$PUERTO" ]; then
    echo "No se encontró el cable serie (/dev/ttyUSB0). Enchufalo o pasá el puerto." >&2
    exit 1
fi

if [ "$ORIGINAL" -eq 1 ]; then
    python3 "$PROYECTO/tools/flashear.py" "$PUERTO" --original
else
    python3 "$PROYECTO/tools/flashear.py" "$PUERTO" "$FIRMWARE"
fi
