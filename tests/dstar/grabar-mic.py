#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Graba el micrófono del handy tal como lo recibe el codificador D-Star.

Transmite de verdad: usá potencia mínima y una carga o una frecuencia libre.

  python3 tests/dstar/grabar-mic.py /dev/ttyUSB0 voz.wav
  python3 tests/dstar/grabar-mic.py /dev/ttyUSB0 ruido.wav --sin-codificar

--sin-codificar transmite tramas de silencio sin hacer trabajar al codificador.
Comparar el ruido de las dos grabaciones, en silencio, dice si el acceso a la
memoria Flash se mete en el micrófono. Cada grabación dura hasta 2,5 segundos.
"""
import argparse
import sys
import time
import wave


def orden(ser, texto):
    ser.reset_input_buffer()
    datos = (texto + "\n").encode("ascii")
    # De a 4 bytes: la entrada comparte línea con el PTT
    for i in range(0, len(datos), 4):
        ser.write(datos[i:i + 4])
        ser.flush()
        time.sleep(0.055)


def leer_hasta(ser, marca, limite):
    fin = time.time() + limite
    texto = ""
    while time.time() < fin:
        texto += ser.read(ser.in_waiting or 1).decode("ascii", errors="ignore")
        i = texto.find(marca)
        if i >= 0 and "\n" in texto[i:]:
            return texto
    return None


def decodificar(texto):
    """Salida de MIC GET -> muestras de 16 bits. Lanza ValueError si llegó incompleta."""
    lineas = [x.strip() for x in texto.splitlines()]
    ini = next(i for i, x in enumerate(lineas) if x.startswith("BANCO MIC n="))
    fin = next(i for i, x in enumerate(lineas) if x.startswith("BANCO MIC FIN"))
    n = int(lineas[ini].split("=")[1])
    suma = int(lineas[fin].split("=")[1])
    hexa = "".join(lineas[ini + 1:fin])
    v = [int(hexa[i:i + 4], 16) for i in range(0, len(hexa), 4)]
    if len(v) != n or sum(v) & 0xFFFFFFFF != suma:
        raise ValueError("la grabación llegó incompleta (%d de %d muestras)" % (len(v), n))
    return [x - 65536 if x > 32767 else x for x in v]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("puerto")
    ap.add_argument("salida", help="archivo .wav")
    ap.add_argument("--sin-codificar", action="store_true")
    args = ap.parse_args()
    try:
        import serial
    except ImportError:
        sys.exit("Falta pyserial: pip install pyserial")

    with serial.Serial(args.puerto, 115200, timeout=0.1) as ser:
        time.sleep(0.2)
        orden(ser, "MIC ON enc=%d" % (0 if args.sin_codificar else 1))
        if not leer_hasta(ser, "BANCO MIC LISTO", 4):
            sys.exit("El handy no aceptó la orden. Tiene que estar prendido, en D-Star y sin transmitir.")
        input("Apretá el PTT del handy, hablá 3 segundos, soltalo y después apretá Enter acá. ")
        orden(ser, "MIC GET")
        texto = leer_hasta(ser, "BANCO MIC FIN", 30)
        if not texto:
            sys.exit("No llegó la grabación.")
    try:
        v = decodificar(texto)
    except (ValueError, StopIteration) as e:
        sys.exit("Error: %s" % (e or "respuesta inesperada"))
    if not v:
        sys.exit("No hubo grabación: la transmisión tiene que ser en D-Star.")
    with wave.open(args.salida, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(8000)
        w.writeframes(b"".join(x.to_bytes(2, "little", signed=True) for x in v))
    print("%s: %.1f s, continua %d" % (args.salida, len(v) / 8000, sum(v) / len(v)))


if __name__ == "__main__":
    main()
