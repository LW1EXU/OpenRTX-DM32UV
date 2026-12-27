#!/usr/bin/env python3
"""
Genera openrtx/include/fonts/adafruit/UbuntuLatin1.h: las letras con acento,
la enie y los signos de apertura que le faltan a la letra Ubuntu del handy.

Usa el mismo criterio que fontconvert de Adafruit (FreeType, 141 dpi, 1 bit),
asi las letras nuevas quedan iguales a las que ya estaban.

Uso:
    pip install freetype-py
    python3 tools/generar-glifos-latinos.py Ubuntu-Regular.ttf

La letra se baja de https://github.com/google/fonts (ufl/ubuntu).
"""
import re
import sys
from pathlib import Path

import freetype

DPI = 141
TAMANOS = [6, 8, 9, 10, 12, 16, 18, 24]
LETRAS = "¡°¿ÁÉÍÑÓÚÜáéíñóúü"  # orden creciente de codigo
FUENTES = Path(__file__).resolve().parent.parent / "firmware/openrtx/include/fonts/adafruit"


def glifo(cara, letra):
    """Devuelve (bytes empaquetados, ancho, alto, avance, xOffset, yOffset)."""
    cara.load_char(letra, freetype.FT_LOAD_TARGET_MONO)
    cara.glyph.render(freetype.FT_RENDER_MODE_MONO)
    bm = cara.glyph.bitmap
    bits = "".join(
        "1" if bm.buffer[y * bm.pitch + x // 8] & (0x80 >> (x & 7)) else "0"
        for y in range(bm.rows)
        for x in range(bm.width)
    )
    bits += "0" * (-len(bits) % 8)
    datos = [int(bits[i:i + 8], 2) for i in range(0, len(bits), 8)]
    return (datos, bm.width, bm.rows, cara.glyph.advance.x >> 6,
            cara.glyph.bitmap_left, 1 - cara.glyph.bitmap_top)


def comprobar(cara, pt):
    """La 'a' generada debe coincidir con la que ya trae la letra del handy."""
    texto = (FUENTES / f"UbuntuRegular{pt}pt7b.h").read_text()
    m = re.search(r"\{([^}]*)\},?\s*// 0x61", texto)
    esperado = [int(v) for v in m.group(1).split(",")][1:]
    if list(glifo(cara, "a")[1:]) != esperado:
        sys.exit(f"{pt} pt: la 'a' no coincide ({glifo(cara, 'a')[1:]} / {esperado})")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    cara = freetype.Face(sys.argv[1])
    sal = [
        "// Letras latinas (acentos, enie y signos de apertura) de Ubuntu Regular.",
        "// Generado por tools/generar-glifos-latinos.py: no editar a mano.",
        "// Ubuntu Font Licence 1.0, igual que UbuntuRegular*.h.",
        "",
        f"#define LATIN_GLYPH_NUM {len(LETRAS)}",
        "",
        "static const uint8_t latinCodepoints[LATIN_GLYPH_NUM] = {",
        "  " + ", ".join(f"0x{ord(c):02X}" for c in LETRAS),
        "};",
        "",
    ]
    for pt in TAMANOS:
        cara.set_char_size(pt << 6, 0, DPI, 0)
        comprobar(cara, pt)
        datos, filas = [], []
        for c in LETRAS:
            d, *medidas = glifo(cara, c)
            filas.append("  { %5d, %3d, %3d, %3d, %4d, %4d },   // 0x%02X '%s'"
                         % (len(datos), *medidas, ord(c), c))
            datos += d
        sal.append(f"static const uint8_t UbuntuLatin{pt}ptBitmaps[] PROGMEM = {{")
        for i in range(0, len(datos), 12):
            sal.append("  " + ", ".join(f"0x{b:02X}" for b in datos[i:i + 12]) + ",")
        sal += ["};", "",
                f"static const GFXglyph UbuntuLatin{pt}ptGlyphs[LATIN_GLYPH_NUM] PROGMEM = {{",
                *filas, "};", ""]
    (FUENTES / "UbuntuLatin1.h").write_text("\n".join(sal), encoding="utf-8")


if __name__ == "__main__":
    main()
