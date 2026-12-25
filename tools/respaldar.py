#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Respalda el DM-32UV por el cable de programación. Solo lee: no escribe nada en el radio.

Lee dos veces cada memoria (programa, 1 MB; datos, 16 MB: codeplug, voces y
calibración), compara las dos copias y las deja en respaldo-radio/ con sus
huellas. Es lo que pide el instalador antes de escribir, y lo que usa para
volver al firmware de fábrica. Hacelo ANTES de instalar OpenRTX.

  python3 tools/respaldar.py /dev/ttyUSB0
  py tools\\respaldar.py COM6

Son cuatro lecturas (las dos de datos tardan unos 11 minutos cada una). Para
cada una hay que apagar el radio y volver a prenderlo cuando lo pide. Si se
corta, se corre de nuevo y sigue por la lectura que falta.
"""
import argparse
import os
import sys

import flashear

MEMORIAS = (('program', 0x100000), ('data', 0x1000000))


def leer(ruta):
    with open(ruta, 'rb') as f:
        return f.read()


def controlar(nombre, datos, tamano):
    if len(datos) != tamano:
        sys.exit('%s: %d bytes, se esperaban %d' % (nombre, len(datos), tamano))
    if datos.count(datos[:1]) == len(datos):
        sys.exit('%s: todos los bytes son iguales, la lectura no sirve' % nombre)
    if nombre.startswith('program') and flashear.MARCA_OPENRTX in datos:
        sys.exit('%s: el radio ya tiene OpenRTX, esto no sería un respaldo de fábrica' % nombre)


def leer_radio(puerto, memoria, ruta, tamano):
    dm32_dump = flashear.preparar_lector()
    parcial = ruta + '.parcial'
    sys.argv = ['dm32_dump.py', puerto, memoria, parcial]
    dm32_dump.main()
    controlar(os.path.basename(ruta), leer(parcial), tamano)
    os.replace(parcial, ruta)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('puerto', help='por ejemplo /dev/ttyUSB0 o COM6')
    puerto = ap.parse_args().puerto

    huellas = []
    for memoria, tamano in MEMORIAS:
        copias = []
        for n in (1, 2):
            nombre = '%s-%d.bin' % (memoria, n)
            ruta = os.path.join(flashear.RESPALDO, nombre)
            if os.path.exists(ruta):
                print('%s: ya está, no se vuelve a leer' % nombre)
            else:
                input('\n%s: apagá el radio (cable puesto) y apretá Enter: ' % nombre)
                leer_radio(puerto, memoria, ruta, tamano)
            datos = leer(ruta)
            controlar(nombre, datos, tamano)
            copias.append(datos)
            huellas.append('%s  %s\n' % (flashear.sha256(datos), nombre))
        if copias[0] != copias[1]:
            sys.exit('%s-1.bin y %s-2.bin son distintos: borrá los dos y volvé a correr esto' % (memoria, memoria))
        print('%s: las dos copias son iguales' % memoria)

    with open(os.path.join(flashear.RESPALDO, 'huellas.txt'), 'w', newline='\n') as f:
        f.writelines(huellas)
    print('\nRespaldo completo en respaldo-radio/. Guardá otra copia de esa carpeta fuera de esta PC.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
