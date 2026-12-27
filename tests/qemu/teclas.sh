#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Prueba de teclado y perilla: verde abre el menú, abajo y verde entran en
# Satélites, rojo dos veces vuelve; después la perilla sube la frecuencia.
# Deja una hoja con cada pantalla para mirarla.
source "$(dirname "${BASH_SOURCE[0]}")/comun.sh"
SAL="$PROYECTO/build_dm32uv/qemu/teclas"
rm -rf "$SAL" "$SAL.txt"
echo "teclas y perilla"

# Paso de DM32_KEYSEQ: banco:bit que se maneja, banco:bit que se lee, duración, pausa
ESPERA="-1:0:1:30:400:0"
VERDE="2:7:1:17:60:300"
ABAJO="2:11:1:18:60:300"
ROJO="2:10:1:17:60:300"
export DM32_KEYSEQ="$ESPERA;$VERDE;$ABAJO;$VERDE;$ROJO;$ROJO"
export DM32_KNOB="14000:+3" DM32_KNOB_EDGE_MS=8
correr 22 "$SAL"

p=$($PANTALLA hoja "$SAL/pantalla.raw" "$SAL/hoja.png")
cuantas=$(echo "$p" | cut -d' ' -f1)
# inicio, principal, menú, menú con Satélites marcado, Satélites, perilla movida
[ "$cuantas" -ge 6 ] && pasa "recorrió las pantallas ($p)" || falla "pocas pantallas ($p)"
inicial=$($PANTALLA franjas "$SAL/pantalla.raw" | sed -n 2p | cut -d' ' -f2)
final=$($PANTALLA franja "$SAL/pantalla.raw")
[ -n "$inicial" ] && [ "$inicial" != "$final" ] \
    && pasa "la perilla cambió la frecuencia" || falla "la frecuencia no cambió con la perilla"
revisar_eventos "$SAL/qemu.txt" 1
echo "  hoja: $SAL/hoja.png"
exit $FALLAS
