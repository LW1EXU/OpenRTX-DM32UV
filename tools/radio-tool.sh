#!/bin/bash
# Compila radio_tool dentro del subproyecto de meson. OpenRTX lo busca al configurar
# (meson.build: find_program('radio_tool')) aunque solo sirve para flashear radios TYT,
# y el subproyecto espera encontrar el programa ya compilado en su carpeta.
#
#   bash tools/radio-tool.sh
set -euo pipefail
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

cd "$PROYECTO/firmware"
[[ -d subprojects/radio_tool ]] || meson subprojects download radio_tool
cd subprojects/radio_tool

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build build -j"$(nproc)"
cp build/radio_tool ./radio_tool
./radio_tool --help | head -1 || true
echo "radio_tool listo"
