#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Herramientas sobre los volcados de pantalla del emulador (DM32_GRAMDUMP:
la GRAM del controlador, 256x320 palabras RGB565 little-endian, de las que se
ven 240x320). Sin dependencias.

    pantalla.py hoja <volcado.raw> <salida.png> [columnas]
        Una hoja con cada pantalla distinta de <volcado.raw>.NNN, en orden.
    pantalla.py franjas <volcado.raw>
        "NNN huella" por cada pantalla distinta, en orden; la huella es la de
        la franja de la frecuencia (filas 60-105).
    pantalla.py franja <archivo.raw>
        La huella de la franja de la frecuencia de un volcado.
    pantalla.py prendidos <archivo.raw>
        Cuántos píxeles no son negros.
"""
import glob
import hashlib
import struct
import sys
import zlib

GW, GH = 256, 320
W, H = 240, 320
FRANJA = (112, 168)  # filas de la frecuencia en la pantalla principal (24pt centrada)


def leer(path):
    raw = open(path, 'rb').read()
    if len(raw) < GW * GH * 2:
        sys.exit('%s: volcado corto (%d bytes)' % (path, len(raw)))
    return struct.unpack('<%dH' % (GW * GH), raw[:GW * GH * 2])


def huella(pix, y0=0, y1=H):
    h = hashlib.md5()
    for y in range(y0, y1):
        h.update(struct.pack('<%dH' % W, *pix[y * GW:y * GW + W]))
    return h.hexdigest()[:12]


def distintas(base):
    vistas, salida = set(), []
    for f in sorted(glob.glob(base + '.[0-9]*')):
        pix = leer(f)
        d = huella(pix)
        if d in vistas:
            continue
        vistas.add(d)
        salida.append((f.rsplit('.', 1)[1], pix))
    return salida


def png(path, ancho, alto, rgb):
    def chunk(tipo, datos):
        c = tipo + datos
        return struct.pack('>I', len(datos)) + c + struct.pack('>I', zlib.crc32(c) & 0xFFFFFFFF)
    filas = b''.join(b'\x00' + bytes(rgb[y * ancho * 3:(y + 1) * ancho * 3]) for y in range(alto))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n'
                           + chunk(b'IHDR', struct.pack('>IIBBBBB', ancho, alto, 8, 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(filas, 6)) + chunk(b'IEND', b''))


def hoja(base, salida, columnas=6):
    cuadros = distintas(base)
    if not cuadros:
        sys.exit('no hay volcados %s.NNN (falta DM32_GRAMSEQ=1)' % base)
    filas = (len(cuadros) + columnas - 1) // columnas
    sw, sh = columnas * (W + 4), filas * (H + 4)
    img = bytearray(b'\x40' * (sw * sh * 3))
    for i, (_, pix) in enumerate(cuadros):
        ox, oy = (i % columnas) * (W + 4), (i // columnas) * (H + 4)
        for y in range(H):
            o = ((oy + y) * sw + ox) * 3
            for x in range(W):
                v = pix[y * GW + x]
                r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
                img[o:o + 3] = bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
                o += 3
    png(salida, sw, sh, img)
    print('%d pantallas: %s' % (len(cuadros), ' '.join(n for n, _ in cuadros)))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    orden = sys.argv[1]
    if orden == 'hoja':
        hoja(sys.argv[2], sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 6)
    elif orden == 'franjas':
        for n, pix in distintas(sys.argv[2]):
            print(n, huella(pix, *FRANJA))
    elif orden == 'franja':
        print(huella(leer(sys.argv[2]), *FRANJA))
    elif orden == 'prendidos':
        print(sum(1 for y in range(H) for v in leer(sys.argv[2])[y * GW:y * GW + W] if v))
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
