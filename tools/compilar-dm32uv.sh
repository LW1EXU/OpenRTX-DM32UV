#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila OpenRTX para el DM-32UV (Linux nativo).
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HERRAMIENTAS="$(cd "$PROYECTO/.." && pwd)/herramientas"
if [ -d "$HERRAMIENTAS/toolchains/csky-miosix-elf-se/bin" ]; then
    export PATH="$HERRAMIENTAS/toolchains/csky-miosix-elf-se/bin:$PATH"
fi
if [ -d "$HERRAMIENTAS/lib/x86_64-linux-gnu" ]; then
    export LD_LIBRARY_PATH="$HERRAMIENTAS/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
fi
cd "$PROYECTO"
VERSION="$(git -C firmware describe --always --dirty 2>/dev/null || echo dev)"
cmake -S firmware/platform/targets/DM-32UV -B build_dm32uv -G Ninja \
    -DMIOSIX_KPATH="$PROYECTO/miosix-kernel/miosix" \
    -DGIT_VERSION="$VERSION" >/dev/null
ninja -C build_dm32uv
csky-miosix-elf-size build_dm32uv/openrtx_dm32uv.elf
ls -l build_dm32uv/openrtx_dm32uv.bin
