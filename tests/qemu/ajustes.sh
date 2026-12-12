#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Prueba de ajustes guardados: primera vuelta, la perilla cambia la frecuencia
# y la perilla de encendido apaga; segunda vuelta, arranca con lo grabado y
# tiene que mostrar la misma frecuencia. Además, nada fuera de la ventana de
# OpenRTX (0xFE0000-0xFEFFFF) puede cambiar en la memoria de datos.
#
# Parte del respaldo del radio (respaldo-radio/data-1.bin) si está, así la
# prueba ve la memoria como es de verdad; si no, de una memoria en blanco.
# El respaldo solo se lee: el emulador escribe en copias.
source "$(dirname "${BASH_SOURCE[0]}")/comun.sh"
SAL="$PROYECTO/build_dm32uv/qemu/ajustes"
rm -rf "$SAL" "$SAL".txt
mkdir -p "$SAL"
echo "ajustes guardados"

if [ -e "$PROYECTO/respaldo-radio/data-1.bin" ]; then
    cp "$PROYECTO/respaldo-radio/data-1.bin" "$SAL/flash-0.bin"
    chmod u+w "$SAL/flash-0.bin"
    origen="del respaldo del radio"
else
    head -c 16777216 /dev/zero | tr '\0' '\377' > "$SAL/flash-0.bin"
    origen="de una memoria en blanco"
fi

# Vuelta 1. La placa suelta el latch al apagar; el emulador no corta la
# alimentación, así que el firmware reinicia con la perilla todavía apagada:
# esos reinicios tocan pines del LCD desde el bootloader (pad_conflict alto).
DM32_SPINOR="$SAL/flash-0.bin" DM32_SPINOR_OUT="$SAL/flash-1.bin" DM32_SPINOR_SYNC=1 \
DM32_KNOB="7000:+3" DM32_KNOB_EDGE_MS=8 DM32_PINSEQ="11000:16:1" \
    correr 15 "$SAL/vuelta-1"
# Vuelta 2: sin cambios, y apaga a los 7 s; no tiene que grabar nada
DM32_SPINOR="$SAL/flash-1.bin" DM32_SPINOR_OUT="$SAL/flash-2.bin" DM32_SPINOR_SYNC=1 \
DM32_PINSEQ="7000:16:1" \
    correr 10 "$SAL/vuelta-2"

if [ -e "$SAL/flash-1.bin" ]; then
    if python3 "$PROYECTO/tests/qemu/comparar-flash.py" "$SAL/flash-0.bin" "$SAL/flash-1.bin" \
        > "$SAL/comparar.txt"; then
        pasa "grabó solo dentro de la ventana, partiendo $origen"
    else
        falla "memoria de datos: $(tail -1 "$SAL/comparar.txt")"
    fi
else
    falla "no se grabó nada en la memoria de datos"
fi

antes=$($PANTALLA franjas "$SAL/vuelta-1/pantalla.raw" | sed -n 2p | cut -d' ' -f2)
guardada=$($PANTALLA franja "$SAL/vuelta-1/pantalla.raw")
leida=$($PANTALLA franja "$SAL/vuelta-2/pantalla.raw")
[ "$antes" != "$guardada" ] && pasa "la perilla cambió la frecuencia" || falla "la frecuencia no cambió"
[ "$leida" = "$guardada" ] && pasa "al volver a prender muestra la frecuencia guardada" \
    || falla "al volver a prender no muestra la frecuencia guardada"
[ "$leida" != "$antes" ] || falla "volvió a la frecuencia de fábrica"
[ -e "$SAL/flash-2.bin" ] && falla "la segunda vuelta grabó sin que nada cambiara" \
    || pasa "apagar sin cambios no graba nada"
# Los reinicios después de apagar dan pad_conflict alto (ver arriba): acá no se
# cuenta; arranque.sh y teclas.sh lo controlan.
revisar_eventos "$SAL/vuelta-2/qemu.txt" 100000
$PANTALLA hoja "$SAL/vuelta-1/pantalla.raw" "$SAL/hoja-1.png" > /dev/null
$PANTALLA hoja "$SAL/vuelta-2/pantalla.raw" "$SAL/hoja-2.png" > /dev/null
exit $FALLAS
