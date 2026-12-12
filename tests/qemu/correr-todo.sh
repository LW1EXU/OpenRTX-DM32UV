#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Nivel 3 de pruebas: todas las pruebas en el emulador del DM-32UV, sobre el
# binario ya compilado (tools/compilar-dm32uv.sh). Sale con 0 si pasan todas.
#
# Uso: bash tests/qemu/correr-todo.sh
AQUI="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
total=0
resumen=""
for prueba in arranque teclas ajustes modos; do
    bash "$AQUI/$prueba.sh"
    r=$?
    total=$((total + r))
    if [ $r -eq 0 ]; then resumen="$resumen\n  PASA  $prueba"; else resumen="$resumen\n  FALLA $prueba ($r)"; fi
done
echo
echo -e "Resumen:$resumen"
[ $total -eq 0 ] && echo "Todo bien." || echo "Hay fallas."
exit $total
