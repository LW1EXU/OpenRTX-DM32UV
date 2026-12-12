#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Corre el firmware compilado en el emulador del DM-32UV durante unos
# segundos, guarda lo que imprime por el puerto serie y una captura de la
# pantalla en PNG.
#
# Uso: bash tools/probar-qemu.sh [segundos] [salida]
#   segundos  cuánto dejarlo correr (por defecto 12)
#   salida    carpeta para los resultados (por defecto build_dm32uv/qemu)
# Variables de entorno del emulador que sirven acá: DM32_KEYSEQ, DM32_KNOB,
# DM32_PTT (simular teclas, perilla, PTT), DM32_GRAMSEQ=1 (una captura por
# cada pantalla nueva), DM32_ADC_VBAT (lectura cruda de la batería; por
# defecto 666, unos 8,0 V con la escala raw/8,32).
set -euo pipefail
export DM32_ADC_VBAT_CH=2
export DM32_ADC_VBAT="${DM32_ADC_VBAT:-666}"
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SEG="${1:-12}"
SAL="${2:-$PROYECTO/build_dm32uv/qemu}"
QEMU="$HOME/herramientas/qemu/build/qemu-system-cskyv2"
APP="$PROYECTO/build_dm32uv/openrtx_dm32uv.bin"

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
# Con DM32_GRAMSEQ=1, una imagen por cada pantalla distinta, en orden
anterior=""
for f in "$SAL"/pantalla.raw.[0-9]*; do
    [ -e "$f" ] || break
    suma=$(md5sum < "$f")
    [ "$suma" = "$anterior" ] && continue
    anterior="$suma"
    python3 "$PROYECTO/tools/pantalla-png.py" "$f" "$SAL/pantalla-${f##*.}.png"
    echo "captura: $SAL/pantalla-${f##*.}.png"
done
