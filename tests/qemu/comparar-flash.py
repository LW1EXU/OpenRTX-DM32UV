#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compara dos imágenes de la memoria de datos (16 MB) y falla si cambió algo
fuera de la ventana que OpenRTX puede escribir.

    python3 comparar-flash.py antes.bin despues.bin [base] [tamaño]

base y tamaño por defecto: 0xFE0000 y 0x10000 (nvmem_DM32UV.c).
Sale con 0 si todo cambio cae dentro de la ventana (y hubo alguno), 1 si no.
"""
import sys

SECTOR = 0x1000


def main():
    antes = open(sys.argv[1], 'rb').read()
    despues = open(sys.argv[2], 'rb').read()
    base = int(sys.argv[3], 0) if len(sys.argv) > 3 else 0xFE0000
    tam = int(sys.argv[4], 0) if len(sys.argv) > 4 else 0x10000
    n = max(len(antes), len(despues))
    antes = antes.ljust(n, b'\xff')
    despues = despues.ljust(n, b'\xff')

    cambiados = [a for a in range(0, n, SECTOR)
                 if antes[a:a + SECTOR] != despues[a:a + SECTOR]]
    fuera = [a for a in cambiados if not base <= a < base + tam]
    print('sectores de 4 KB cambiados: %d' % len(cambiados))
    for a in cambiados:
        print('  0x%06X%s' % (a, '' if base <= a < base + tam else '  FUERA DE LA VENTANA'))
    if fuera:
        print('FALLA: se escribió fuera de 0x%06X-0x%06X' % (base, base + tam - 1))
        return 1
    if not cambiados:
        print('FALLA: no se guardó nada')
        return 1
    print('OK: todo dentro de 0x%06X-0x%06X' % (base, base + tam - 1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
