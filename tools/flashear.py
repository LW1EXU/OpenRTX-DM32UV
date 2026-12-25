#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Escribe un firmware en el DM-32UV por el cable de programación.

Usa el lector de OpenDMR (tools/externas/opendmr): el bootloader interno del
HR_C7000 carga ese lector en la RAM del radio y el lector escribe la memoria
de programa desde 0xC000, solo los sectores que cambian, y después relee todo
y lo compara. El bootloader de Baofeng (debajo de 0xC000) no se toca: esta
herramienta no tiene forma de pedirlo. La memoria de datos (calibración,
codeplug) tampoco.

  py tools/flashear.py COM6 build_dm32uv/openrtx_dm32uv.bin
  py tools/flashear.py COM6 releases/v0.1.0/openrtx-dm32uv-v0.1.0.bin
  py tools/flashear.py COM6 --original        el firmware de fábrica, del respaldo
  py tools/flashear.py --revisar archivo.bin  solo los controles, sin tocar el radio

Cómo: el radio apagado con el cable puesto, correr esto, y cuando lo pida
prender el radio sin tocar ninguna tecla (pantalla negra y LED apagado
mientras trabaja es normal). Al terminar, apagar y prender el radio.
"""
import argparse
import datetime
import hashlib
import os
import sys
import tempfile
import time

PROYECTO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(PROYECTO, 'tools', 'externas', 'opendmr'))

APP_START = 0xC000           # la aplicación; debajo, el bootloader de Baofeng
PROGRAM_SIZE = 0x100000      # memoria de programa, 1 MB
APP_MAX = PROGRAM_SIZE - APP_START
MARCA_OPENRTX = b'hrc7000_dm32uv'  # la placa de miosix del DM-32UV, en el binario
RESPALDO = os.path.join(PROYECTO, 'respaldo-radio')
REGISTRO = os.path.join(PROYECTO, 'releases', 'registro-flasheos.txt')
ESPERA_S = 300


def sha256(datos):
    return hashlib.sha256(datos).hexdigest()


def archivo_huellas():
    """Las huellas del respaldo: las de tools/respaldar.py (huellas.txt, no va a git) si están."""
    propio = os.path.join(RESPALDO, 'huellas.txt')
    return propio if os.path.exists(propio) else os.path.join(RESPALDO, 'SHA256SUMS.txt')


def huella_anotada(nombre):
    """La huella de un archivo del respaldo según archivo_huellas()."""
    with open(archivo_huellas()) as f:
        for linea in f:
            partes = linea.split()
            if len(partes) == 2 and partes[1] == nombre:
                return partes[0].lower()
    sys.exit('%s no tiene %s' % (os.path.basename(archivo_huellas()), nombre))


def imagen_original():
    """La aplicación de fábrica: el respaldo desde 0xC000, si sus huellas están bien."""
    nombre = 'program-1.bin'
    if not os.path.exists(os.path.join(RESPALDO, nombre)):
        sys.exit('Falta respaldo-radio/%s: sin el respaldo no se puede volver al original' % nombre)
    with open(os.path.join(RESPALDO, nombre), 'rb') as f:
        datos = f.read()
    if len(datos) != PROGRAM_SIZE:
        sys.exit('%s: %d bytes, se esperaba 1 MB' % (nombre, len(datos)))
    if sha256(datos) != huella_anotada(nombre):
        sys.exit('%s: la huella no coincide con %s; no se usa' % (nombre, os.path.basename(archivo_huellas())))
    return datos[APP_START:], 'firmware de fábrica (respaldo-radio/%s desde 0xC000)' % nombre


def imagen_archivo(ruta, otro):
    with open(ruta, 'rb') as f:
        datos = f.read()
    if not datos:
        sys.exit('%s: vacío' % ruta)
    if len(datos) > APP_MAX:
        sys.exit('%s: %d bytes, el máximo desde 0xC000 es %d' % (ruta, len(datos), APP_MAX))
    if len(datos) == PROGRAM_SIZE:
        sys.exit('%s: es una imagen entera de 1 MB (con bootloader): no se escribe' % ruta)
    if MARCA_OPENRTX not in datos and not otro:
        sys.exit('%s: no es un OpenRTX para el DM-32UV (no tiene "%s"); con --otro se escribe igual'
                 % (ruta, MARCA_OPENRTX.decode()))
    return datos, os.path.relpath(os.path.abspath(ruta), PROYECTO)


def preparar_lector():
    import dm32_dump

    def esperar_bootloader(port):
        print('>>> PRENDÉ EL RADIO AHORA, sin tocar ninguna tecla. Espero hasta %d minutos...'
              % (ESPERA_S // 60), flush=True)
        port.timeout = 1
        visto = b''
        fin = time.time() + ESPERA_S
        while not visto.endswith(dm32_dump.BOOT_REQUEST):
            b = port.read(1)
            if not b:
                if time.time() > fin:
                    sys.exit('No apareció el bootloader: apagá el radio y probá de nuevo')
                continue
            visto = visto[-3:] + b
        port.write(dm32_dump.BOOT_ANSWER)
        time.sleep(0.05)
        print('>>> Radio detectado, trabajando (pantalla negra y LED apagado es normal)...', flush=True)

    dm32_dump.wait_for_bootloader = esperar_bootloader
    if not os.path.exists(dm32_dump.FONT):
        dm32_dump.Screen.line = lambda self, *a, **k: None  # sin la fuente: solo la barra
    return dm32_dump


def anotar(texto):
    os.makedirs(os.path.dirname(REGISTRO), exist_ok=True)
    with open(REGISTRO, 'a', encoding='utf-8') as f:
        f.write(texto + '\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('puerto', nargs='?', help='por ejemplo COM6')
    ap.add_argument('archivo', nargs='?', help='el firmware (.bin, desde 0xC000)')
    ap.add_argument('--original', action='store_true', help='el firmware de fábrica del respaldo')
    ap.add_argument('--otro', action='store_true', help='un .bin que no es OpenRTX (por ejemplo OpenDMR)')
    ap.add_argument('--revisar', action='store_true', help='solo los controles, sin radio')
    ap.add_argument('--si', action='store_true', help='sin preguntar antes de empezar')
    args = ap.parse_args()

    if args.revisar and args.puerto and not args.archivo:
        args.archivo, args.puerto = args.puerto, None  # --revisar archivo.bin
    if args.original == bool(args.archivo):
        ap.error('un archivo o --original, uno de los dos')
    if not args.revisar and not args.puerto:
        ap.error('falta el puerto (por ejemplo COM6)')

    datos, origen = imagen_original() if args.original else imagen_archivo(args.archivo, args.otro)
    sectores = (len(datos) + 0xFFF) // 0x1000
    huella = sha256(datos)
    print('Firmware:  %s' % origen)
    print('Tamaño:    %d bytes (%d sectores de 4 KB)' % (len(datos), sectores))
    print('SHA-256:   %s' % huella)
    print('Destino:   memoria de programa 0x%06X-0x%06X; el bootloader (0x000000-0x%06X) no se toca'
          % (APP_START, APP_START + sectores * 0x1000 - 1, APP_START - 1))
    if args.revisar:
        print('Controles bien. (--revisar: no se tocó el radio)')
        return 0

    if not args.si:
        r = input('Apagá el radio (cable puesto) y escribí SI para seguir: ')
        if r.strip().upper() != 'SI':
            print('Cancelado.')
            return 1

    dm32_dump = preparar_lector()
    with tempfile.TemporaryDirectory() as tmp:
        ruta = os.path.join(tmp, 'app.bin')
        with open(ruta, 'wb') as f:
            f.write(datos)
        sys.argv = ['dm32_dump.py', args.puerto, 'program', ruta, '--write', '--start', hex(APP_START)]
        cuando = datetime.datetime.now().strftime('%Y-%m-%d %H:%M')
        error = None
        try:
            dm32_dump.main()
        except SystemExit as e:
            if e.code not in (None, 0):
                error = e.code
        except Exception as e:  # el puerto que no existe, el cable que se sale...
            error = '%s: %s' % (type(e).__name__, e)
        if error is not None:
            anotar('%s  FALLA  %s  %s  %s' % (cuando, args.puerto, huella[:16], origen))
            print('\nNo se terminó de escribir: %s' % error)
            print('El bootloader no se tocó: apagá el radio y volvé a correr esto.')
            return 1
    anotar('%s  OK     %s  %s  %s' % (cuando, args.puerto, huella[:16], origen))
    print('\nListo: escrito y comparado. Apagá el radio y volvé a prenderlo.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
