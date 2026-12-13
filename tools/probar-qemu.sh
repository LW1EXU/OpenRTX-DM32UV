#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Corre el firmware compilado en dm32uv-qemu (Linux nativo).
set -euo pipefail
export DM32_ADC_VBAT_CH=2
export DM32_ADC_VBAT="${DM32_ADC_VBAT:-666}"
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HERRAMIENTAS="$(cd "$PROYECTO/.." && pwd)/herramientas"
SEG="${1:-12}"
SAL="${2:-$PROYECTO/build_dm32uv/qemu}"
if [ -x "$HERRAMIENTAS/herramientas/qemu/build/qemu-system-cskyv2" ]; then
    QEMU="$HERRAMIENTAS/herramientas/qemu/build/qemu-system-cskyv2"
else
    QEMU="$HOME/herramientas/qemu/build/qemu-system-cskyv2"
fi
if [ -d "$HERRAMIENTAS/lib/x86_64-linux-gnu" ]; then
    export LD_LIBRARY_PATH="$HERRAMIENTAS/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
fi
APP="${APP_BIN:-$PROYECTO/build_dm32uv/openrtx_dm32uv.bin}"

mkdir -p "$SAL"
rm -f "$SAL"/pantalla*.raw "$SAL"/pantalla*.raw.* "$SAL"/pantalla*.png
bash "$PROYECTO/tools/imagen-qemu.sh" "$APP" "$SAL/openrtx-qemu.bin"

set +e
DM32_GRAMDUMP="$SAL/pantalla.raw" timeout "$SEG" "$QEMU" -M dm32 -cpu ck803 \
    -display none -serial file:"$SAL/serie.txt" -monitor none \
    -kernel "$SAL/openrtx-qemu.bin" 2> "$SAL/qemu.txt"
set -e

echo "--- puerto serie ---"
cat "$SAL/serie.txt"
echo "--- emulador (avisos) ---"
grep -v '^$' "$SAL/qemu.txt" | tail -20
if [ ! -e "$SAL/pantalla.raw" ]; then
    echo "sin captura de pantalla"
    exit 0
fi
python3 "$PROYECTO/tools/pantalla-png.py" "$SAL/pantalla.raw" "$SAL/pantalla.png"
echo "captura final: $SAL/pantalla.png"
anterior=""
for f in "$SAL"/pantalla.raw.[0-9]*; do
    [ -e "$f" ] || break
    suma=$(md5sum < "$f")
    [ "$suma" = "$anterior" ] && continue
    anterior="$suma"
    python3 "$PROYECTO/tools/pantalla-png.py" "$f" "$SAL/pantalla-${f##*.}.png"
    echo "captura: $SAL/pantalla-${f##*.}.png"
done
