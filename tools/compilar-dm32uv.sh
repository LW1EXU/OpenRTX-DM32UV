#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Compila OpenRTX para el DM-32UV (firmware/platform/targets/DM-32UV).
# Resultado: build_dm32uv/openrtx_dm32uv.bin (la aplicación, para 0x0300C000).
#
# Uso: bash tools/compilar-dm32uv.sh
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$PROYECTO"
VERSION="$(git -C firmware describe --always --dirty 2>/dev/null || echo dev)"
cmake -S firmware/platform/targets/DM-32UV -B build_dm32uv -G Ninja \
    -DMIOSIX_KPATH="$PROYECTO/miosix-kernel/miosix" \
    -DGIT_VERSION="$VERSION" >/dev/null
ninja -C build_dm32uv
csky-miosix-elf-size build_dm32uv/openrtx_dm32uv.elf
ls -l build_dm32uv/openrtx_dm32uv.bin
