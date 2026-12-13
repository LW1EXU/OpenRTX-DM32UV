#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila OpenRTX para el DM-32UV (Linux nativo).
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HERRAMIENTAS="$(cd "$PROYECTO/.." && pwd)/herramientas"
for p in \
    "$HERRAMIENTAS/toolchains/csky-miosix-elf-se/bin" \
    "$HOME/toolchains/csky-miosix-elf-se/bin" \
    "/opt/csky-miosix-elf-se/bin"; do
    if [ -d "$p" ]; then
        export PATH="$p:$PATH"
    fi
done
if [ -d "$HERRAMIENTAS/lib/x86_64-linux-gnu" ]; then
    export LD_LIBRARY_PATH="$HERRAMIENTAS/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
fi
if [ -d "$PROYECTO/firmware/platform/targets/DM-32UV" ]; then
    FIRMWARE="$PROYECTO/firmware"
elif [ -d "$PROYECTO/../OpenRTX-DM32UV-firmware/platform/targets/DM-32UV" ]; then
    FIRMWARE="$(cd "$PROYECTO/../OpenRTX-DM32UV-firmware" && pwd)"
else
    echo "No se encontró el árbol de firmware DM-32UV" >&2
    exit 1
fi
if [ -d "$PROYECTO/miosix-kernel/miosix" ]; then
    MIOSIX="$PROYECTO/miosix-kernel/miosix"
elif [ -d "$PROYECTO/../OpenRTX-DM32UV-miosix/miosix" ]; then
    MIOSIX="$(cd "$PROYECTO/../OpenRTX-DM32UV-miosix/miosix" && pwd)"
else
    echo "No se encontró miosix-kernel/miosix" >&2
    exit 1
fi
cd "$PROYECTO"
# DIAG_AFCAP=1 compila la build de diagnóstico (volcado AF de APRS por UART0)
# en build_dm32uv_diag/, separada de la build normal.
BUILD=build_dm32uv
EXTRA=()
if [ "${DIAG_AFCAP:-0}" = "1" ]; then
    BUILD=build_dm32uv_diag
    EXTRA=(-DDIAG_AFCAP=ON)
fi
VERSION="$(git -C "$FIRMWARE" describe --always --dirty 2>/dev/null || echo dev)"
# Si la caché de CMake se generó desde otro árbol (p. ej. el repo viejo de
# submódulos), se borra solo la caché para reconfigurar desde el actual.
if [ -f "$BUILD/CMakeCache.txt" ] && \
   ! grep -q "^CMAKE_HOME_DIRECTORY:INTERNAL=$FIRMWARE/platform/targets/DM-32UV\$" "$BUILD/CMakeCache.txt"; then
    echo "Caché de CMake de otro árbol: se reconfigura $BUILD" >&2
    rm -rf "$BUILD/CMakeCache.txt" "$BUILD/CMakeFiles"
fi
cmake -S "$FIRMWARE/platform/targets/DM-32UV" -B "$BUILD" -G Ninja \
    -DMIOSIX_KPATH="$MIOSIX" \
    -DGIT_VERSION="$VERSION" "${EXTRA[@]}" >/dev/null
ninja -C "$BUILD"
csky-miosix-elf-size "$BUILD"/openrtx_dm32uv.elf
ls -l "$BUILD"/openrtx_dm32uv.bin
