#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Banco de pruebas M17 / D-Star: compila (build de Linux) y corre.
# Uso: bash tools/banco-digital/correr.sh [m17|dstar|tx|todo] [transmisiones]
set -euo pipefail
F="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../firmware" && pwd)"
[[ -d "$F/build_linux" ]] || meson setup --buildtype=debugoptimized "$F/build_linux"
meson compile -C "$F/build_linux" banco_digital >/dev/null
"$F/build_linux/banco_digital" "${1:-todo}" "${2:-10}" | grep -v '^radio_linux'
