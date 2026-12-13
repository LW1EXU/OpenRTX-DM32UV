#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Arma una imagen de 1 MB de la memoria de programa para el emulador:
# el bootloader de fábrica de este radio (los primeros 48 KB del respaldo)
# más una aplicación en 0x0300C000. Es SOLO para el emulador: nunca se
# flashea ni se comparte (contiene código de Baofeng).
#
# Uso: bash tools/imagen-qemu.sh <aplicacion.bin> <salida.bin>
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP="${1:?uso: imagen-qemu.sh <aplicacion.bin> <salida.bin>}"
OUT="${2:?uso: imagen-qemu.sh <aplicacion.bin> <salida.bin>}"
RESPALDO="$PROYECTO/respaldo-radio/program-1.bin"

TAM=$(stat -c %s "$APP")
if (( TAM > 0xF4000 )); then
    echo "error: la aplicación ocupa $TAM bytes, el máximo es $((0xF4000))" >&2
    exit 1
fi
# 1 MB en 0xFF (flash borrada), el bootloader en 0 (o stub abierto en 0x1000), la aplicación en 0xC000
head -c $((0x100000)) /dev/zero | tr '\0' '\377' > "$OUT"
if [ -r "$RESPALDO" ]; then
    dd if="$RESPALDO" of="$OUT" bs=1 count=$((0xC000)) conv=notrunc status=none
else
    # Stub abierto CK803S (8 bytes en 0x03001000): lrw r0, 0x0300C000; jmp r0
    printf '\x01\x10\x00\x78\x00\xc0\x00\x03' | dd of="$OUT" bs=1 seek=$((0x1000)) conv=notrunc status=none
fi
dd if="$APP" of="$OUT" bs=4096 seek=$((0xC000 / 4096)) conv=notrunc status=none
echo "imagen: $OUT (aplicación de $TAM bytes en 0x0300C000)"
