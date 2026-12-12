#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Convierte el volcado de pantalla del emulador (DM32_GRAMDUMP: la GRAM del
# controlador, 256x320 palabras RGB565 little-endian) en un PNG de 240x320.
# Sin dependencias: escribe el PNG a mano con zlib.
#
# Uso: python3 tools/pantalla-png.py <volcado.raw> <salida.png>
import struct
import sys
import zlib

GRAM_W, GRAM_H = 256, 320
W, H = 240, 320


def png_chunk(kind, data):
    chunk = kind + data
    return (struct.pack(">I", len(data)) + chunk
            + struct.pack(">I", zlib.crc32(chunk) & 0xFFFFFFFF))


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: pantalla-png.py <volcado.raw> <salida.png>")
    raw = open(sys.argv[1], "rb").read()
    if len(raw) < GRAM_W * GRAM_H * 2:
        sys.exit(f"volcado corto: {len(raw)} bytes")
    pix = struct.unpack(f"<{GRAM_W * GRAM_H}H", raw[:GRAM_W * GRAM_H * 2])

    rows = bytearray()
    for y in range(H):
        rows.append(0)  # filtro PNG "none"
        base = y * GRAM_W
        for x in range(W):
            v = pix[base + x]
            r, g, b = (v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F
            rows += bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4),
                           (b << 3) | (b >> 2)))

    png = (b"\x89PNG\r\n\x1a\n"
           + png_chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
           + png_chunk(b"IDAT", zlib.compress(bytes(rows), 9))
           + png_chunk(b"IEND", b""))
    open(sys.argv[2], "wb").write(png)


if __name__ == "__main__":
    main()
