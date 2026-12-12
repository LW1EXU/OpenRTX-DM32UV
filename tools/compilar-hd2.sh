#!/bin/bash
# Compila el port de OpenRTX al Ailunce HD2 (mismo chip que el DM-32UV). Sirve para
# comprobar que el compilador csky-miosix-elf y miosix funcionan, antes de tener el
# objetivo del DM-32UV. El resultado no se flashea en el DM-32UV.
#
#   wsl -d Ubuntu --exec bash -l ~/OpenRTX-DM32UV/tools/compilar-hd2.sh
#
# Necesita firmware/ en una rama que tenga platform/targets/HD2 (main o upstream/Ailunce-HD2).
set -euo pipefail

PROYECTO=~/OpenRTX-DM32UV
FUENTE=$PROYECTO/firmware/platform/targets/HD2
BUILD=$PROYECTO/firmware/build_hd2

command -v csky-miosix-elf-gcc > /dev/null || {
    echo "Falta csky-miosix-elf-gcc en el PATH: correr tools/armar-compilador.sh y abrir bash con -l"
    exit 1
}
[[ -f $FUENTE/CMakeLists.txt ]] || { echo "firmware/ no tiene platform/targets/HD2"; exit 1; }

cmake -S "$FUENTE" -B "$BUILD" -G Ninja -DMIOSIX_KPATH="$PROYECTO/miosix-kernel/miosix"
cmake --build "$BUILD"
ls -l "$BUILD"/openrtx_hd2*
csky-miosix-elf-size "$BUILD"/openrtx_hd2 2> /dev/null || csky-miosix-elf-size "$BUILD"/openrtx_hd2.elf
