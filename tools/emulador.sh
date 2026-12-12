#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila OpenRTX para la PC (objetivo linux, con SDL) y corre pruebas o lo abre.
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FIRMWARE="$PROYECTO/firmware"
BUILD="$FIRMWARE/build_linux"
cd "$FIRMWARE"

[[ -d "$BUILD" ]] || meson setup "$BUILD"
meson compile -C "$BUILD" openrtx_linux

case "${1:-abrir}" in
    compilar) ;;
    pruebas)  meson test -C "$BUILD" --suite OpenRTX ;;
    abrir)    "$BUILD/openrtx_linux" ;;
    *)        echo "Uso: emulador.sh [abrir|compilar|pruebas]"; exit 1 ;;
esac
