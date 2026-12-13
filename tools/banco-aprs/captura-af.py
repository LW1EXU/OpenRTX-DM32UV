#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Recibe por /dev/ttyUSB0 las capturas AF de APRS RX que manda la build de
diagnóstico (DIAG_AFCAP=1), las guarda en capturas/ como .raw (s16le 8 kHz) y
.wav, y las analiza: nivel, tasa de muestreo medida, energía 1200/2200 Hz y
decodificación con el demodulador real del firmware (banco).
Uso: python3 tools/banco-aprs/captura-af.py [/dev/ttyUSB0] [cantidad]
"""
import math, os, struct, subprocess, sys, time, wave
import serial

AQUI = os.path.dirname(os.path.abspath(__file__))
SAL = os.path.join(AQUI, "capturas")

def goertzel(x, f, fs=8000.0):
    w = 2 * math.pi * f / fs; c = 2 * math.cos(w); s1 = s2 = 0.0
    for v in x:
        s0 = v + c * s1 - s2; s2 = s1; s1 = s0
    return (s1 * s1 + s2 * s2 - c * s1 * s2) / max(1, len(x)) ** 2

def analizar(path, x, hdr):
    n, ms, nmed, flags, crc, dec = hdr
    m = sum(x) / len(x)
    rms = math.sqrt(sum((v - m) ** 2 for v in x) / len(x))
    pk = max(abs(v - m) for v in x)
    print(f"  muestras={n}  tasa medida={nmed*1000/max(ms,1):.0f} Hz  DC={m:.0f}  RMS={rms:.0f}  pico={pk:.0f}")
    print(f"  firmware: flags={flags} crcErr={crc} decodificados={dec}")
    # Energía por tono en ventanas de 50 ms: muestra dónde está el paquete
    seg = 400; filas = []
    for i in range(0, len(x) - seg, seg):
        w = [v - m for v in x[i:i + seg]]
        e = {f: goertzel(w, f) for f in (600, 1200, 1700, 2200, 3000)}
        filas.append((i / 8000, e))
    activos = [r for r in filas if r[1][1200] + r[1][2200] > 4 * (r[1][600] + r[1][3000] + 1)]
    print(f"  ventanas con AFSK: {len(activos)}/{len(filas)}")
    if activos:
        m12 = sum(r[1][1200] for r in activos) / len(activos)
        m22 = sum(r[1][2200] for r in activos) / len(activos)
        print(f"  twist 2200/1200 = {10*math.log10((m22+1e-9)/(m12+1e-9)):+.1f} dB")
    banco = os.path.join(AQUI, "banco")
    if os.path.exists(banco):
        r = subprocess.run([banco, path], capture_output=True, text=True)
        print("  banco (demod del firmware en PC):", r.stdout.strip())

def main():
    port = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyUSB0"
    cuantas = int(sys.argv[2]) if len(sys.argv) > 2 else 5
    os.makedirs(SAL, exist_ok=True)
    s = serial.Serial(port, 115200, timeout=0.2)
    buf = b""; k = 0
    print(f"Escuchando {port} (115200). Esperando capturas AFCAP1 al cerrar el squelch...")
    while k < cuantas:
        buf += s.read(8192)
        i = buf.find(b"\nAFCAP1")
        if i < 0:
            buf = buf[-16:]; continue
        need = i + 7 + 24
        while len(buf) < need:
            buf += s.read(8192)
        hdr = struct.unpack("<6I", buf[i + 7:i + 31])
        n = hdr[0]; end = i + 31 + 2 * n + 4
        t0 = time.time()
        while len(buf) < end and time.time() - t0 < 15:
            buf += s.read(16384)
        if len(buf) < end:
            print("captura incompleta, descartada"); buf = b""; continue
        raw = buf[i + 31:i + 31 + 2 * n]
        ok = buf[end - 4:end] == b"FIN\n"
        buf = buf[end:]
        stamp = time.strftime("%Y%m%d-%H%M%S")
        base = os.path.join(SAL, f"afcap-{stamp}-{k}")
        open(base + ".raw", "wb").write(raw)
        with wave.open(base + ".wav", "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(8000); w.writeframes(raw)
        x = struct.unpack(f"<{n}h", raw)
        print(f"\nCaptura {k}: {base}.wav {'(OK)' if ok else '(sin FIN: posible pérdida de bytes)'}")
        analizar(base + ".raw", x, hdr)
        k += 1

if __name__ == "__main__":
    main()
