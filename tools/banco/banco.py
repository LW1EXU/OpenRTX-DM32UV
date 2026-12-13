#!/usr/bin/env python3
"""Manda una orden al banco APRS del handy y espera la respuesta BANCO.
Uso: banco.py "<orden>" [segundos]"""
import sys, time, serial

orden = sys.argv[1]
espera = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
s = serial.Serial("/dev/ttyUSB0", 115200, timeout=0.1)
s.reset_input_buffer()
# El handy vacía la UART cada ~25 ms y su FIFO es chica: de a 4 bytes
datos = (orden + "\n").encode()
for i in range(0, len(datos), 4):
    s.write(datos[i:i + 4])
    s.flush()
    time.sleep(0.06)
buf = b""
fin = time.time() + espera
while time.time() < fin:
    buf += s.read(4096)
    i = buf.find(b"BANCO ")
    if i >= 0 and b"\n" in buf[i:]:
        break
txt = buf.decode("latin1", "replace")
lineas = [l for l in txt.splitlines() if l.startswith("BANCO")]
print("\n".join(lineas) if lineas else "SIN RESPUESTA (%d bytes): %r" % (len(buf), txt[-200:]))
