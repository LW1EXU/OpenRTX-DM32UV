#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Funciones comunes de las pruebas en el emulador. Se incluye con "source".

PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
pantalla() { python3 "$PROYECTO/tests/qemu/pantalla.py" "$@"; }
PANTALLA=pantalla
FALLAS=0

pasa() { echo "  PASA  $*"; }
falla() { echo "  FALLA $*"; FALLAS=$((FALLAS + 1)); }

# Corre el firmware: correr <segundos> <carpeta>; el entorno DM32_* se hereda.
# La pantalla se guarda cuando pasa DM32_GRAMQUIET ms sin escrituras. El firmware
# la redibuja cada 100 ms, así que el silencio tiene que ser bastante más corto:
# con 100 ms justos, que saliera una captura dependía del azar.
correr() {
    mkdir -p "$(dirname "$2")"
    DM32_GRAMSEQ=1 DM32_GRAMQUIET="${DM32_GRAMQUIET:-50}" \
        bash "$PROYECTO/tools/probar-qemu.sh" "$1" "$2" > "$2.txt" 2>&1
}

# Contadores de eventos raros del emulador: revisar_eventos <qemu.txt> [máximo de pad_conflict]
revisar_eventos() {
    local linea
    linea=$(grep 'dm32-events:' "$1" | tail -1)
    if [ -z "$linea" ]; then
        falla "el emulador no dejó su resumen de eventos ($1)"
        return
    fi
    local mal=""
    for c in unimp unassigned ssi_discard nor_wel adc_pad i2c_nak; do
        v=$(echo "$linea" | sed -n "s/.* $c=\([0-9]*\).*/\1/p")
        [ "${v:-0}" -eq 0 ] || mal="$mal $c=$v"
    done
    v=$(echo "$linea" | sed -n 's/.* pad_conflict=\([0-9]*\).*/\1/p')
    [ "${v:-0}" -le "${2:-1}" ] || mal="$mal pad_conflict=$v"
    if [ -z "$mal" ]; then pasa "sin eventos raros del emulador"; else falla "eventos del emulador:$mal"; fi
}
