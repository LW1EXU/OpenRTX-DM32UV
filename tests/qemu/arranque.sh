#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Prueba de arranque: miosix arranca con los relojes correctos, la pantalla
# muestra algo y el emulador no ve accesos raros.
source "$(dirname "${BASH_SOURCE[0]}")/comun.sh"
SAL="$PROYECTO/build_dm32uv/qemu/arranque"
rm -rf "$SAL" "$SAL.txt"
echo "arranque"
# DM32_LENTO multiplica el tiempo en una PC lenta, igual que en ajustes.sh
correr $((10 * ${DM32_LENTO:-1})) "$SAL"

grep -q "Miosix v" "$SAL/serie.txt" && pasa "miosix arrancó" || falla "miosix no arrancó (serie.txt)"
grep -q "OS Timer freq = 84000000 Hz" "$SAL/serie.txt" \
    && pasa "reloj APB a 84 MHz" || falla "el reloj no quedó en 84 MHz"
if [ -e "$SAL/pantalla.raw" ]; then
    n=$($PANTALLA prendidos "$SAL/pantalla.raw")
    [ "$n" -gt 1000 ] && pasa "pantalla con contenido ($n píxeles)" || falla "pantalla casi negra ($n píxeles)"
    p=$($PANTALLA hoja "$SAL/pantalla.raw" "$SAL/hoja.png")
    cuantas=$(echo "$p" | cut -d' ' -f1)
    [ "$cuantas" -ge 2 ] && pasa "pantalla de inicio y principal ($p)" || falla "una sola pantalla ($p)"
else
    falla "sin captura de pantalla"
fi
revisar_eventos "$SAL/qemu.txt" 1
exit $FALLAS
