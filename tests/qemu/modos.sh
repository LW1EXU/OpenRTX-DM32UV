#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Prueba de modos de radio (FM -> M17 -> D-Star -> FM) y menú D-Star en QEMU.
# Mantiene pulsada SK1 (KEY_MONI, col 2 = PTB19) para enganchar el menú macro,
# pulsa 5 tres veces (FM -> M17 -> DSTAR -> FM), suelta el menú macro y abre
# Settings -> D-Star para confirmar que la pantalla y el heap aguantan bien.
source "$(dirname "${BASH_SOURCE[0]}")/comun.sh"
SAL="$PROYECTO/build_dm32uv/qemu/modos"
rm -rf "$SAL" "$SAL.txt"
echo "modos FM / M17 / D-Star"

# Paso de DM32_KEYSEQ: banco:bit que se maneja, banco:bit que se lee, duración, pausa
ESPERA="-1:0:1:30:400:0"
SK1_LATCH="-1:0:1:19:900:400"
SK1_CORTA="-1:0:1:19:80:400"
TECLA_5="2:8:1:19:80:450"
VERDE="2:7:1:17:60:300"
ABAJO="2:11:1:18:60:250"
ROJO="2:10:1:17:60:300"

# FM -> (latch) M17 -> (unlatch, ver M17) -> (latch) D-Star -> (unlatch, ver D-Star)
# -> Menu -> Settings (3x abajo) -> D-Star (4x abajo) -> volver
export DM32_KEYSEQ="$ESPERA;$SK1_LATCH;$TECLA_5;$SK1_CORTA;$SK1_LATCH;$TECLA_5;$SK1_CORTA;$VERDE;$ABAJO;$ABAJO;$ABAJO;$VERDE;$ABAJO;$ABAJO;$ABAJO;$ABAJO;$VERDE;$ROJO;$ROJO;$ROJO"
correr 28 "$SAL"

p=$($PANTALLA hoja "$SAL/pantalla.raw" "$SAL/hoja.png")
cuantas=$(echo "$p" | cut -d' ' -f1)
[ "$cuantas" -ge 7 ] && pasa "recorrió FM -> M17 -> D-Star -> FM y menús ($p)" \
    || falla "pocas pantallas al cambiar modos ($p)"

revisar_eventos "$SAL/qemu.txt" 1
echo "  hoja: $SAL/hoja.png"
exit $FALLAS
