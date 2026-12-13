#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila el banco APRS (host) contra el aprs.c del firmware -> tools/banco-aprs/banco
set -euo pipefail
AQUI="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
F="$AQUI/../../firmware"
gcc -O2 -w -I"$F/openrtx/include" -I"$F/platform/targets/linux" \
    -o "$AQUI/banco" "$AQUI/banco.c" "$AQUI/demod2.c" "$F/openrtx/src/protocols/APRS/aprs.c" -lm -lpthread
echo "$AQUI/banco"
