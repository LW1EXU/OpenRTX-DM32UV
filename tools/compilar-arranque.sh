#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Compila la prueba mínima de arranque (tests/arranque) para el DM-32UV.
# Resultado: build_arranque/arranque.bin (la aplicación, para 0x0300C000).
#
# Uso: bash tools/compilar-arranque.sh
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$PROYECTO"
cmake -S tests/arranque -B build_arranque -G Ninja -DMIOSIX_KPATH="$PROYECTO/miosix-kernel/miosix" >/dev/null
ninja -C build_arranque
csky-miosix-elf-size build_arranque/arranque.elf
ls -l build_arranque/arranque.bin
