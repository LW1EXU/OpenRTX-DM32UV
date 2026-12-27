#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Banco de audio D-Star: mide en la PC el mismo codificador que va en el handy.

  python3 tests/dstar/banco.py                 mide y falla si la calidad bajó
  python3 tests/dstar/banco.py --wav salida/   además deja los audios para escuchar
  python3 tests/dstar/banco.py --voz mia.wav   mide con una grabación propia
  python3 tests/dstar/banco.py --contra v0.4.4 mide además otra versión del repositorio

Necesita gcc, git, numpy y scipy. La primera vez baja a ~/.cache/banco-dstar las
voces y las herramientas de comparación, que no son parte de este repositorio:
  - va3bpf/dmr-vocoder: voces de prueba (THCHS-30, Apache 2.0) y el codificador de
    OpenDMR, que se ejecuta aparte y solo para comparar (no se copia su código);
  - szechyjs/mbelib: decodificador AMBE libre (ISC); no coincide con los radios Icom;
  - g4klx/ircDDBGateway: voz codificada por chips AMBE comerciales;
  - PESQ, ITU-T P.862 (solo para evaluación).

Qué mide:
  - PESQ (1 a 4,5): parecido entre la voz original y la que sale del receptor;
  - tono y bandas: se decodifica voz hecha por un chip comercial, se vuelve a
    codificar y se cuenta cuánto se aparta de lo que había elegido el chip;
  - cadena: una transmisión entera con el código del handy. Micrófono con su
    continua y su golpe al arrancar, AGC, codificador, señal GMSK, ruido de radio
    y nuestro receptor. No cubre los chips de radio ni el parlante.
"""
import argparse
import json
import os
import subprocess
import sys
import wave
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from scipy.signal import butter, lfilter, resample_poly, sosfiltfilt

RAIZ = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CACHE = os.path.join(os.environ.get("XDG_CACHE_HOME", os.path.expanduser("~/.cache")), "banco-dstar")
# Versión fija: desde esta, el receptor de OpenDMR sigue las reglas medidas en un IC-705.
# Las anteriores, y mbelib, siguen otras, y con ellas una voz mala en un Icom mide bien.
VOC_REV = "acc30fbb6d6dc6f9e6251fa011eafb56e56bf074"
VOC = os.path.join(CACHE, "dmr-vocoder-" + VOC_REV[:7])
BIN = os.path.join(VOC, "bin")
CHIP = os.path.join(CACHE, "ircDDBGateway", "Data")
IDIOMAS = ("es_ES", "en_GB", "fr_FR", "it_IT", "de_DE")

# Mínimos aceptados (v0.4.4 daba 2,16 y 1,96)
PESQ_MIN = 2.88
# Los avisos grabados con chips marcan menos bandas sonoras que la voz en vivo de un
# IC-705, que es la referencia elegida: por eso se admite esta diferencia.
BANDAS_MAX = 2.0


def correr(*cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.returncode:
        raise RuntimeError("%s: %s" % (" ".join(cmd), (r.stderr or r.stdout)[-400:]))
    return r.stdout


def preparar():
    os.makedirs(os.path.join(CACHE, "tmp"), exist_ok=True)
    for repo, destino in (("va3bpf/dmr-vocoder", VOC), ("g4klx/ircDDBGateway", os.path.dirname(CHIP))):
        if not os.path.isdir(destino):
            print("Bajando", repo, flush=True)
            correr("git", "clone", "-q", "https://github.com/" + repo, destino)
            if destino == VOC:
                correr("git", "-C", VOC, "checkout", "-q", VOC_REV)
    if not os.path.exists(os.path.join(BIN, "dstar_mbelib")):
        print("Preparando las herramientas de comparación", flush=True)
        correr("sh", "fetch_refs.sh", cwd=VOC)
        correr("sh", "c/build.sh", cwd=VOC)


def compilar(rev=None):
    """Compila las herramientas con el firmware actual o con el de otra versión."""
    fw, dest = os.path.join(RAIZ, "firmware"), os.path.join(CACHE, "tmp", "actual")
    if rev:
        dest = os.path.join(CACHE, "tmp", "rev-" + correr("git", "-C", RAIZ, "rev-parse", rev + "^{commit}")[:12])
        fw = os.path.join(dest, "firmware")
        os.makedirs(dest, exist_ok=True)
        tar = subprocess.run(["git", "-C", RAIZ, "archive", rev, "firmware/openrtx"], capture_output=True, check=True)
        subprocess.run(["tar", "-x", "-C", dest], input=tar.stdout, check=True)
    os.makedirs(dest, exist_ok=True)
    src = os.path.join(fw, "openrtx", "src")
    ds = os.path.join(src, "protocols", "DSTAR")
    inc = ["-I" + ds, "-I" + os.path.join(fw, "openrtx", "include")]
    cli, cadena = os.path.join(dest, "dstar_cli"), os.path.join(dest, "cadena")
    correr("gcc", "-O2", *inc, "-o", cli, os.path.join(RAIZ, "tests/dstar/dstar_cli.c"),
           os.path.join(ds, "dstar_fec.c"))
    objs = []
    for f in ("dstar_vocoder", "dstar_fec", "dstar_gmsk", "dstar_proto"):
        objs.append(os.path.join(dest, f + ".o"))
        correr("gcc", "-O2", *inc, "-c", "-o", objs[-1], os.path.join(ds, f + ".c"))
    correr("g++", "-O2", "-std=c++17", *inc, "-o", cadena, os.path.join(RAIZ, "tests/dstar/cadena.cpp"),
           os.path.join(ds, "dstar_codec_worker.cpp"), os.path.join(src, "core", "dsp.cpp"), *objs, "-lpthread")
    with open(os.path.join(ds, "dstar_codec_worker.cpp"), encoding="utf-8") as f:
        return cli, cadena, "emphPrev" in f.read()


def pesq(ref, deg):
    return float(correr(os.path.join(BIN, "pesq_nb"), ref, deg).split()[-1])


def leer_wav(ruta):
    with wave.open(ruta) as w:
        if w.getsampwidth() != 2:
            raise SystemExit("%s: tiene que ser de 16 bits" % ruta)
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").astype(float)[::w.getnchannels()]
        if w.getframerate() != 8000:
            g = np.gcd(8000, w.getframerate())
            x = resample_poly(x, 8000 // g, w.getframerate() // g)
    x = sosfiltfilt(butter(4, [100, 3700], "band", fs=8000, output="sos"), x)
    x = x[:len(x) // 160 * 160]
    e = (x.reshape(-1, 160) ** 2).mean(1)
    return x * min(3000 / np.sqrt(e[e > e.max() / 1000].mean()), 30000 / abs(x).max())


def guardar_wav(ruta, x):
    with wave.open(ruta, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(8000)
        w.writeframes(x.astype("<i2").tobytes())


def medir_voz(cli, nombre, ruta, wav):
    base = os.path.join(CACHE, "tmp", nombre)
    leer_wav(ruta).astype("<i2").tofile(base + ".raw")
    notas = []
    for quien, cmd in (("nuestro", [cli, "enc"]), ("opendmr", [os.path.join(BIN, "dstar_cli"), "enc"])):
        correr(*cmd, base + ".raw", base + "." + quien)
        for dec in ("dstar_cli", "dstar_mbelib"):
            sal = "%s.%s.%s" % (base, quien, dec)
            correr(os.path.join(BIN, dec), base + "." + quien, sal)
            notas.append(pesq(base + ".raw", sal))
        if wav:
            guardar_wav(os.path.join(wav, "%s-%s.wav" % (nombre, quien)), np.fromfile(sal, "<i2"))
    if wav:
        guardar_wav(os.path.join(wav, nombre + "-original.wav"), np.fromfile(base + ".raw", "<i2"))
    return notas


# Condiciones de la cadena: nivel de voz en el micrófono, ruido de sala y ruido de radio (%)
CADENA = (("mic normal, señal limpia", 1000, 10, 0), ("mic bajo, señal limpia", 300, 10, 0),
          ("mic fuerte, señal limpia", 6000, 10, 0), ("sala ruidosa (15 dB)", 1000, 178, 0),
          ("señal de radio con ruido", 1000, 10, 45))


def medir_cadena(cadena, ruta, cond, marca, realce=True):
    """-> PESQ de una transmisión entera y errores de bit por cuadro."""
    _, nivel, sala, radio = cond
    nombre = os.path.splitext(os.path.basename(ruta))[0]
    base = os.path.join(CACHE, "tmp", "%s-%s-%d-%d-%d" % (marca, nombre, nivel, sala, radio))
    x = leer_wav(ruta)
    rng = np.random.default_rng(1)
    t = np.arange(len(x)) / 8000
    # Continua de unos 2470 y el conversor que tarda unos 150 ms en llegar a ella
    m = x * nivel / 3000 + 2470 + 9500 * np.exp(-t / 0.05) + rng.normal(0, sala, len(x))
    # El firmware realza los agudos antes de codificar: se compara con la voz realzada
    ref = lfilter([1, -0.9], [1], x) if realce else x
    np.clip(ref * 3000 / np.sqrt(np.mean(ref ** 2)), -32768, 32767).astype("<i2").tofile(base + ".ref")
    np.clip(m, -32768, 32767).astype("<i2").tofile(base + ".mic")
    enviadas, llegaron, errores = map(int, correr(cadena, base + ".mic", base + ".ambe", str(radio)).split())
    correr(os.path.join(BIN, "dstar_cli"), base + ".ambe", base + ".sal")
    return pesq(base + ".ref", base + ".sal"), errores / max(llegaron, 1), llegaron / max(enviadas, 1)


def tramas(cli, ruta):
    return np.array([[int(v) for v in ln.split()] for ln in correr(cli, "dump", ruta).splitlines()])


def medir_chip(cli, idioma):
    """-> fracción de tono igual, bandas sonoras distintas (de 8), con voz de un chip AMBE."""
    orig = os.path.join(CHIP, idioma + ".ambe")
    base = os.path.join(CACHE, "tmp", idioma)
    correr(os.path.join(BIN, "dstar_cli"), orig, base + ".raw")
    correr(cli, "enc", base + ".raw", base + ".re")
    a, b = tramas(cli, orig), tramas(cli, base + ".re")
    mejor = (-1.0, 8.0)
    for ret in range(-3, 4):  # el codificador atrasa la voz algún cuadro
        x, y = a[max(0, -ret):], b[max(0, ret):]
        n = min(len(x), len(y))
        x, y = x[:n], y[:n]
        voz = (x[:, 1] > 0) & (y[:, 1] > 0) & (x[:, 3] > 12)
        son = voz & (x[:, 2] & 3 > 0)
        tono = float(np.mean(abs(np.log2(y[son, 1] / x[son, 1])) < 0.07))
        dist = float(np.mean([bin(p ^ q).count("1") for p, q in zip(x[voz, 2], y[voz, 2])]))
        mejor = max(mejor, (tono, dist), key=lambda t: t[0])
    return mejor


def guardar(ruta, res):
    if ruta:
        with open(ruta, "w", encoding="utf-8") as f:
            json.dump(res, f, ensure_ascii=False, indent=1, default=lambda v: v.item())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--voz", nargs="+", help="grabaciones .wav propias en lugar de las de prueba")
    ap.add_argument("--wav", help="carpeta donde dejar los audios")
    ap.add_argument("--json", help="guarda además los resultados en este archivo")
    ap.add_argument("--contra", help="otra versión (etiqueta o commit) para comparar")
    args = ap.parse_args()
    preparar()
    cli, cadena, realce = compilar()
    otra = compilar(args.contra) if args.contra else None
    if args.wav:
        os.makedirs(args.wav, exist_ok=True)
    d = os.path.join(VOC, "data", "thchs30")
    voces = args.voz or sorted(os.path.join(d, f) for f in os.listdir(d) if f.endswith(".wav"))
    nombres = [os.path.splitext(os.path.basename(v))[0] for v in voces]
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        r = np.array(list(ex.map(lambda v: medir_voz(cli, v[0], v[1], args.wav), zip(nombres, voces))))
        chip = [] if args.voz else list(ex.map(lambda i: medir_chip(cli, i), IDIOMAS))
    print("%-14s %28s   %28s" % ("PESQ", "receptor OpenDMR", "receptor mbelib"))
    print("%-14s %14s %13s   %14s %13s" % ("", "nuestro", "OpenDMR", "nuestro", "OpenDMR"))
    for n, f in list(zip(nombres, r)) + [("promedio", r.mean(0))]:
        print("%-14s %14.2f %13.2f   %14.2f %13.2f" % (n, f[0], f[2], f[1], f[3]))
    res = {"voces": [dict(voz=n, nuestro=f[0], opendmr=f[2]) for n, f in zip(nombres, r)],
           "nuestro": r[:, 0].mean(), "opendmr": r[:, 2].mean(), "contra": args.contra, "cadena": []}
    if otra:
        with ThreadPoolExecutor(os.cpu_count()) as ex:
            v = np.array(list(ex.map(lambda v: medir_voz(otra[0], args.contra + "-" + v[0], v[1], args.wav),
                                     zip(nombres, voces))))
        print("%-14s %14.2f %13s   %14.2f" % (args.contra, v[:, 0].mean(), "", v[:, 1].mean()))
        res["otra"] = v[:, 0].mean()
        for d, f in zip(res["voces"], v):
            d["otra"] = f[0]

    print("\nCadena completa    %s" % ("PESQ  errores/cuadro" + ("   PESQ " + args.contra if otra else "")))
    llegan = 1.0
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        for cond in CADENA:
            c = np.mean(list(ex.map(lambda v: medir_cadena(cadena, v, cond, "a", realce), voces)), 0)
            fila = dict(caso=cond[0], nuestro=c[0], errores=c[1])
            extra = ""
            if otra:
                fila["otra"] = np.mean(list(ex.map(lambda v: medir_cadena(otra[1], v, cond, "b", otra[2]), voces)), 0)[0]
                extra = "%14.2f" % fila["otra"]
            res["cadena"].append(fila)
            print("  %-26s %.2f  %6.2f %s" % (cond[0], c[0], c[1], extra))
            llegan = min(llegan, c[2])
    print("  cuadros que llegan: %.1f %%" % (100 * llegan))
    if args.voz:
        return guardar(args.json, res)
    tono, bandas = np.mean(chip, 0)
    print("\nContra un chip AMBE: tono igual %.1f %%, bandas distintas %.2f de 8" % (100 * tono, bandas))
    pasa = r[:, 0].mean() >= PESQ_MIN and bandas <= BANDAS_MAX and llegan >= 0.98
    res.update(tono=tono, bandas=bandas, llegan=llegan, pasa=pasa)
    guardar(args.json, res)
    if not pasa:
        sys.exit("FALLA: mínimo PESQ %.2f, máximo de bandas distintas %.2f, cuadros 98 %%" % (PESQ_MIN, BANDAS_MAX))
    print("PASA")


if __name__ == "__main__":
    main()
