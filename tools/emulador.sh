#!/bin/bash
# Compila OpenRTX para la PC (objetivo linux, con ventana SDL) y lo abre.
#
#   wsl -d Ubuntu --exec bash ~/OpenRTX-DM32UV/tools/emulador.sh            compila y abre
#   wsl -d Ubuntu --exec bash ~/OpenRTX-DM32UV/tools/emulador.sh compilar   solo compila
#   wsl -d Ubuntu --exec bash ~/OpenRTX-DM32UV/tools/emulador.sh pruebas    corre las pruebas automáticas
#
# La ventana aparece en Windows gracias a WSLg. Teclas del emulador: ver
# firmware/platform/targets/linux/emulator/ (flechas, Enter, Escape, números).
set -euo pipefail

FIRMWARE=~/OpenRTX-DM32UV/firmware
BUILD=$FIRMWARE/build_linux
cd "$FIRMWARE"

[[ -d $BUILD ]] || meson setup "$BUILD"
meson compile -C "$BUILD" openrtx_linux

case "${1:-abrir}" in
    compilar) ;;
    pruebas)  meson test -C "$BUILD" ;;
    abrir)    "$BUILD"/openrtx_linux ;;
    *)        echo "Uso: emulador.sh [abrir|compilar|pruebas]"; exit 1 ;;
esac
