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

def tasa_por_simbolos(x):
    """M17/D-Star: 4800 baudios exactos. La energía de las transiciones tiene una
    línea en 4800 Hz que a 8 kHz aparece en fs-4800. Se ubica con Goertzel fino
    y se despeja la tasa real: fs = 4800 / (1 - f_obs/8000)."""
    d = [(x[i] - x[i - 1]) ** 2 for i in range(1, len(x))]
    m = sum(d) / len(d); d = [v - m for v in d]
    best = max((goertzel(d, f / 10.0), f / 10.0) for f in range(31500, 32500))
    f0 = best[1]
    # refinar a 0.01 Hz
    best = max((goertzel(d, f0 + k / 100.0), f0 + k / 100.0) for k in range(-10, 11))
    fobs = best[1]
    return 4800.0 / (1.0 - fobs / 8000.0) * 8000.0 / 8000.0, fobs

def analizar(path, x, hdr, modo):
    n, ms, nmed, drops, c1, c2, c3 = hdr
    m = sum(x) / len(x)
    rms = math.sqrt(sum((v - m) ** 2 for v in x) / len(x))
    pk = max(abs(v - m) for v in x)
    print(f"  modo={modo} muestras={n}  tasa (reloj de la radio)={nmed*1000/max(ms,1):.0f} Hz  descartes={drops}  DC={m:.0f}  RMS={rms:.0f}  pico={pk:.0f}")
    if modo == "A":
        print(f"  firmware: flags={c1} crcErr={c2} decodificados={c3}")
    if modo in ("M", "D"):
        fs, fobs = tasa_por_simbolos(x)
        print(f"  línea de símbolos en {fobs:.2f} Hz -> tasa de muestreo real ~ {fs:.1f} Hz ({(fs/8000-1)*1e6:+.0f} ppm)")
        dig = os.path.join(AQUI, "..", "..", "firmware", "build_linux", "banco_digital")
        if os.path.exists(dig):
            r = subprocess.run([dig, "archivo-" + ("m17" if modo == "M" else "dstar"), path], capture_output=True, text=True)
            print("  banco_digital:", " ".join(l for l in r.stdout.splitlines() if not l.startswith("radio_linux")))
        return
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
    print(f"Escuchando {port} (115200). Esperando capturas AFCAP2 (APRS, M17, D-Star)...")
    while k < cuantas:
        buf += s.read(8192)
        while True:
            ts = [x for x in (buf.find(b"\nTXSTAT "), buf.find(b"\nSYS ")) if x >= 0]
            t = min(ts) if ts else -1
            e = buf.find(b"\n", t + 1) if t >= 0 else -1
            if t < 0 or e < 0:
                break
            linea = buf[t + 1:e].decode(errors="replace")
            print(time.strftime("%H:%M:%S"), linea, flush=True)
            open(os.path.join(SAL, "sys.log" if linea.startswith("SYS") else "txstat.log"), "a").write(time.strftime("%Y-%m-%d %H:%M:%S ") + linea + "\n")
            buf = buf[:t] + buf[e:]
        i = buf.find(b"\nAFCAP2")
        if i < 0:
            keep = max(buf.rfind(b"\nTXSTAT"), buf.rfind(b"\nSYS "))
            buf = buf[keep:] if keep >= 0 else buf[-16:]; continue
        need = i + 8 + 28
        while len(buf) < need:
            buf += s.read(8192)
        modo = chr(buf[i + 7])
        hdr = struct.unpack("<7I", buf[i + 8:i + 36])
        n = hdr[0]; end = i + 36 + 2 * n + 4
        t0 = time.time()
        while len(buf) < end and time.time() - t0 < 15:
            buf += s.read(16384)
        if len(buf) < end:
            print("captura incompleta, descartada"); buf = b""; continue
        raw = buf[i + 36:i + 36 + 2 * n]
        ok = buf[end - 4:end] == b"FIN\n"
        buf = buf[end:]
        stamp = time.strftime("%Y%m%d-%H%M%S")
        base = os.path.join(SAL, f"afcap-{modo}-{stamp}-{k}")
        open(base + ".raw", "wb").write(raw)
        with wave.open(base + ".wav", "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(8000); w.writeframes(raw)
        x = struct.unpack(f"<{n}h", raw)
        print(f"\nCaptura {k}: {base}.wav {'(OK)' if ok else '(sin FIN: posible pérdida de bytes)'}")
        analizar(base + ".raw", x, hdr, modo)
        k += 1

if __name__ == "__main__":
    main()
