#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila OpenRTX para la PC (objetivo linux, con SDL) y corre pruebas o lo abre.
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
if [ -f "$PROYECTO/firmware/meson.build" ]; then
    FIRMWARE="$PROYECTO/firmware"
elif [ -f "$PROYECTO/../OpenRTX-DM32UV-firmware/meson.build" ]; then
    FIRMWARE="$(cd "$PROYECTO/../OpenRTX-DM32UV-firmware" && pwd)"
else
    echo "No se encontró el árbol de firmware (meson.build)" >&2
    exit 1
fi
BUILD="$FIRMWARE/build_linux"
cd "$FIRMWARE"

[[ -d "$BUILD" ]] || meson setup --buildtype=debugoptimized "$BUILD"

case "${1:-abrir}" in
    compilar)
        meson compile -C "$BUILD" openrtx_linux openrtx_linux_dm32uv
        ;;
    pruebas)
        meson compile -C "$BUILD" openrtx_linux openrtx_linux_dm32uv
        meson test -C "$BUILD" --suite OpenRTX
        ;;
    abrir)
        meson compile -C "$BUILD" openrtx_linux
        "$BUILD/openrtx_linux"
        ;;
    dm32uv)
        meson compile -C "$BUILD" openrtx_linux_dm32uv
        "$BUILD/openrtx_linux_dm32uv"
        ;;
    *)
        echo "Uso: emulador.sh [abrir|dm32uv|compilar|pruebas]"
        exit 1
        ;;
esac
