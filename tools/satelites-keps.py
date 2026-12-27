#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Actualiza Keplerianos (TLE), QTH manual y reloj UTC del OpenRTX DM-32UV.

Usa la consola serie del cable de programación (UART0, 115200 baud, envío
pausado de 4 bytes cada 60 ms porque comparte línea con el PTT). Los datos se
guardan exclusivamente dentro de la ventana segura 0xFE8000-0xFEFFFF.

Ejemplos:
  python3 tools/satelites-keps.py /dev/ttyUSB0 --sync-hora --celestrak
  python3 tools/satelites-keps.py /dev/ttyUSB0 --sync-hora --qth GF05tj --tle amateur.txt

Antes de una versión nueva, para renovar los datos que trae el firmware:
  python3 tools/satelites-keps.py --actualizar-firmware
"""
import argparse
import pathlib
import re
import datetime
import json
import math
import sys
import time
import urllib.request

try:
    import serial
except ImportError:
    serial = None

# Formato JSON (OMM): el TLE clásico no alcanza para los números de catálogo de
# más de 5 cifras, que ya tienen los satélites nuevos.
CELESTRAK_URLS = [
    "https://celestrak.org/NORAD/elements/gp.php?GROUP=amateur&FORMAT=json",
    "https://celestrak.org/NORAD/elements/gp.php?GROUP=stations&FORMAT=json",
]
CELESTRAK_UNO = "https://celestrak.org/NORAD/elements/gp.php?CATNR={}&FORMAT=json"

# Catálogo de perfiles RF amateur (NORAD ID -> lista de perfiles nombre/dl/ul/ctcss*10/flags)
# flags: 1=ENABLED, 2=APRS(ARISS), 4=RX_ONLY
# Frecuencias: amsat.org (17/12/2026) y ariss.org (22/12/2026). Son las mismas de
# firmware/openrtx/src/core/sat_store.c: cambiar en los dos lados.
SAT_PROFILES = {
    25544: [
        ("ISS FM",   437800000, 145990000,  670, 1),
        ("ISS APRS", 437825000, 437825000,    0, 3),
    ],
    27607: [("SO-50",    436795000, 145850000,  670, 1)],
    61781: [("AO-123",   435400000, 145850000,  670, 1)],
    43017: [("AO-91",    145960000, 435250000,  670, 1)],
    43678: [("PO-101",   145900000, 437500000, 1413, 1)],
    101101: [("SO-131",  436888000, 145925000,    0, 1)],
    67291: [("RS95S",    436950000, 145920000,  670, 1)],
    59112: [("SONATE-2", 145825000, 145825000,    0, 3)],
    44909: [("RS-44 BCN",435605000,         0,    0, 5)],
    63217: [("TEVEL2-1", 436400000, 145970000,    0, 1)],
     7530: [("AO-7 BCN", 145977500,         0,    0, 5)],
    24278: [("FO-29 BCN",435795000,         0,    0, 5)],
}


# Los que trae el firmware de fábrica: voz en FM y APRS que un handy puede usar
DE_FABRICA = [25544, 27607, 61781, 43017, 43678, 101101, 67291, 59112, 44909]
SAT_STORE_C = (pathlib.Path(__file__).resolve().parent.parent
               / "firmware/openrtx/src/core/sat_store.c")


def parse_norad(field):
    """Número de catálogo de un TLE, también en Alpha-5 (A1101 = 101101)."""
    s = field.strip()
    if s[0].isdigit():
        return int(s)
    letras = "ABCDEFGHJKLMNPQRSTUVWXYZ"  # sin I ni O
    return (letras.index(s[0]) + 10) * 10000 + int(s[1:])


def tle_checksum_ok(line):
    if len(line) < 69:
        return False
    total = sum(int(c) if c.isdigit() else (c == "-") for c in line[:68])
    return line[68].isdigit() and total % 10 == int(line[68])


def parse_omm(text):
    """Datos orbitales en JSON (OMM) de CelesTrak."""
    parsed = {}
    for o in json.loads(text):
        epoch = datetime.datetime.fromisoformat(o["EPOCH"].rstrip("Z"))
        start = datetime.datetime(epoch.year, 1, 1)
        day = (epoch - start) / datetime.timedelta(days=1) + 1.0
        parsed[int(o["NORAD_CAT_ID"])] = (
            epoch.year, day, float(o["INCLINATION"]), float(o["RA_OF_ASC_NODE"]),
            float(o["ECCENTRICITY"]), float(o["ARG_OF_PERICENTER"]),
            float(o["MEAN_ANOMALY"]), float(o["MEAN_MOTION"]), float(o["BSTAR"]))
    return parsed


def epoch_utc(keps):
    return (datetime.datetime(keps[0], 1, 1, tzinfo=datetime.timezone.utc)
            + datetime.timedelta(days=keps[1] - 1.0))


def descargar(url):
    print(f"Descargando {url} ...")
    try:
        with urllib.request.urlopen(url, timeout=15) as resp:
            return parse_omm(resp.read().decode("utf-8", errors="ignore"))
    except (OSError, ValueError, KeyError) as e:
        print(f"  no se pudo: {e}")
        return {}


def parse_tle_exp(field):
    s = field.strip()
    if not s or s == "00000-0" or s == "00000+0":
        return 0.0
    sign = -1.0 if s[0] == "-" else 1.0
    if s[0] in "+-":
        s = s[1:]
    # Format: MMMMM±E -> 0.MMMMM * 10^(±E)
    for i in range(1, len(s)):
        if s[i] in "+-":
            mant = float("0." + s[:i])
            exp = int(s[i:])
            return sign * mant * (10.0 ** exp)
    return 0.0


def parse_tles(text):
    lines = [ln.strip() for ln in text.splitlines() if ln.strip()]
    parsed = {}
    i = 0
    while i + 2 < len(lines):
        if lines[i + 1].startswith("1 ") and lines[i + 2].startswith("2 "):
            if not (tle_checksum_ok(lines[i + 1]) and tle_checksum_ok(lines[i + 2])):
                print(f"TLE dañado, se ignora: {lines[i]}")
                i += 3
                continue
            l1, l2 = lines[i + 1], lines[i + 2]
            try:
                norad = parse_norad(l1[2:7])
                yr2 = int(l1[18:20])
                year = 2000 + yr2 if yr2 < 57 else 1900 + yr2
                day = float(l1[20:32])
                bstar = parse_tle_exp(l1[53:61])
                incl = float(l2[8:16])
                raan = float(l2[17:25])
                ecc = float("0." + l2[26:33].strip())
                argp = float(l2[34:42])
                mo = float(l2[43:51])
                no = float(l2[52:63])
                parsed[norad] = (year, day, incl, raan, ecc, argp, mo, no, bstar)
            except ValueError:
                pass
            i += 3
        else:
            i += 1
    return parsed


def maidenhead_to_latlon(grid):
    g = grid.strip()
    if len(g) < 4:
        raise ValueError("Grid Maidenhead inválido: " + grid)
    lon = -180.0 + (ord(g[0].upper()) - ord("A")) * 20.0 + int(g[2]) * 2.0
    lat = -90.0 + (ord(g[1].upper()) - ord("A")) * 10.0 + int(g[3]) * 1.0
    if len(g) >= 6:
        lon += (ord(g[4].lower()) - ord("a")) * (2.0 / 24.0) + (1.0 / 24.0)
        lat += (ord(g[5].lower()) - ord("a")) * (1.0 / 24.0) + (0.5 / 24.0)
    else:
        lon += 1.0
        lat += 0.5
    return int(round(lat * 1e6)), int(round(lon * 1e6))


def send_cmd(ser, cmd, expect_prefix, timeout=4.0):
    ser.reset_input_buffer()
    data = (cmd + "\n").encode("ascii")
    # Envío pausado (4 B cada 55 ms) para no saturar FIFO UART0 compartida con PTT
    for off in range(0, len(data), 4):
        ser.write(data[off:off + 4])
        ser.flush()
        time.sleep(0.055)
    deadline = time.time() + timeout
    buf = ""
    while time.time() < deadline:
        chunk = ser.read(ser.in_waiting or 1)
        if chunk:
            buf += chunk.decode("ascii", errors="ignore")
            for ln in buf.split("\n")[:-1]:  # solo líneas completas
                if expect_prefix in ln:
                    return ln.strip()
    return None


def bajar_celestrak():
    tles = {}
    for url in CELESTRAK_URLS:
        tles.update(descargar(url))
    for norad in SAT_PROFILES:
        if tles and norad not in tles:
            tles.update(descargar(CELESTRAK_UNO.format(norad)))
    if not tles:
        sys.exit("No se pudieron bajar los datos orbitales. El radio queda como estaba.")
    return tles


def actualizar_firmware(tles):
    """Reescribe la tabla defaultSats de sat_store.c."""
    out = []
    viejo = None
    for norad in DE_FABRICA:
        if norad not in tles:
            sys.exit(f"Falta el satélite {norad}: no se cambió nada.")
        yr, day, incl, raan, ecc, argp, mo, no, bstar = tles[norad]
        viejo = min(viejo or (yr, day), (yr, day))
        for name, dl, ul, ct, fl in SAT_PROFILES[norad]:
            flags = ["SAT_FLAG_ENABLED"]
            flags += ["SAT_FLAG_APRS"] if fl & 2 else []
            flags += ["SAT_FLAG_RX_ONLY"] if fl & 4 else []
            out.append(
                "    {\n"
                f'        .name = "{name}",\n'
                f"        .noradId = {norad}u,\n"
                f"        .dlHz = {dl}u,\n"
                f"        .ulHz = {ul}u,\n"
                f"        .txCtcssX10 = {ct}u,\n"
                f"        .flags = {' | '.join(flags)},\n"
                "        .reserved = 0u,\n"
                f"        .keps = {{ {yr}u, {day:.8f}, {incl:.4f}, {raan:.4f}, {ecc:.7f}, "
                f"{argp:.4f}, {mo:.4f}, {no:.8f}, {bstar:.8g} }}\n"
                "    },\n")
    src = SAT_STORE_C.read_text(encoding="utf-8")
    src, n = re.subn(r"(static const sat_entry_t defaultSats\[\] = \{\n).*?(\};\n)",
                     lambda m: m.group(1) + "".join(out) + m.group(2), src, flags=re.S)
    src, a = re.subn(r"#define DEFAULT_TLE_YEAR .*", f"#define DEFAULT_TLE_YEAR {viejo[0]}u", src)
    src, d = re.subn(r"#define DEFAULT_TLE_DAY .*", f"#define DEFAULT_TLE_DAY  {int(viejo[1])}u", src)
    if (n, a, d) != (1, 1, 1):
        sys.exit("No encontré la tabla en sat_store.c")
    SAT_STORE_C.write_text(src, encoding="utf-8")
    print(f"{len(out)} satélites escritos en {SAT_STORE_C.name}, datos del día {viejo[1]:.1f}")


def main():
    ap = argparse.ArgumentParser(description="Carga TLEs, QTH y hora UTC en OpenRTX DM-32UV")
    ap.add_argument("puerto", nargs="?", help="Puerto serie (ej. /dev/ttyUSB0 o COM6)")
    ap.add_argument("--sync-hora", action="store_true", help="Sincroniza reloj RTC en UTC")
    ap.add_argument("--qth", help="QTH manual en Maidenhead (ej. GF05tj)")
    ap.add_argument("--lat", type=float, help="Latitud manual en grados (ej. -34.6037)")
    ap.add_argument("--lon", type=float, help="Longitud manual en grados (ej. -58.3816)")
    ap.add_argument("--alt", type=int, default=25, help="Altitud en metros (default 25)")
    ap.add_argument("--celestrak", action="store_true", help="Descarga TLEs frescos de CelesTrak")
    ap.add_argument("--tle", help="Archivo TLE local")
    ap.add_argument("--actualizar-firmware", action="store_true",
                    help="Renueva los datos de fábrica en el código, sin el radio")
    args = ap.parse_args()
    if args.actualizar_firmware:
        actualizar_firmware(bajar_celestrak())
        return
    if not args.puerto:
        ap.error("falta el puerto serie")
    if serial is None:
        sys.exit("Falta pyserial. Instalalo o usá PYTHONPATH=herramientas/pydeps.")

    tles = {}
    if args.tle:
        with open(args.tle, "r", encoding="utf-8", errors="ignore") as f:
            tles.update(parse_tles(f.read()))
    if args.celestrak:
        tles.update(bajar_celestrak())

    with serial.Serial(args.puerto, 115200, timeout=0.1) as ser:
        time.sleep(0.2)
        pong = send_cmd(ser, "PING", "BANCO PONG")
        if not pong:
            sys.exit("El handy no respondió PING. Verificá cable, puerto y que esté prendido.")
        print("Conectado:", pong)

        if args.sync_hora:
            # El envío tarda cerca de medio segundo: mandar la hora en que termina,
            # y esperar para que termine justo con el cambio de segundo.
            tarda = 0.055 * 6 + 0.02
            fin = math.ceil(time.time() + tarda + 0.05)
            cmd = datetime.datetime.fromtimestamp(fin, datetime.timezone.utc).strftime(
                "TIME %Y-%m-%d %H:%M:%S")
            time.sleep(max(0.0, fin - tarda - time.time()))
            r = send_cmd(ser, cmd, "SAT TIME")
            print("RTC:", r or "SIN RESPUESTA")

        if args.qth or (args.lat is not None and args.lon is not None):
            if args.qth:
                lat_u, lon_u = maidenhead_to_latlon(args.qth)
            else:
                lat_u = int(round(args.lat * 1e6))
                lon_u = int(round(args.lon * 1e6))
            r = send_cmd(ser, f"SATQTH {lat_u} {lon_u} {args.alt}", "SAT QTH")
            print("QTH:", r or "SIN RESPUESTA")

        if tles:
            matched = []
            for norad, profiles in SAT_PROFILES.items():
                if norad in tles:
                    for prof in profiles:
                        matched.append((norad, prof, tles[norad]))
            if not matched:
                sys.exit("Ningún satélite del perfil amateur se encontró en los TLEs.")
            print(f"Cargando {len(matched)} satélites...")
            now = datetime.datetime.now(datetime.timezone.utc)
            for norad, prof, keps in matched:
                edad = (now - epoch_utc(keps)).days
                if edad > 14:
                    print(f"  ojo: los datos de {prof[0]} tienen {edad} días")
            r = send_cmd(ser, "SATCLR", "SAT CLR")
            print(" ", r)
            fallas = 0
            for norad, (name, dl, ul, ct, fl), keps in matched:
                yr, day, incl, raan, ecc, argp, mo, no, bstar = keps
                cmd = (f"SATADD {name}|{norad}|{dl}|{ul}|{ct}|{fl}|"
                       f"{yr}|{day:.8f}|{incl:.4f}|{raan:.4f}|{ecc:.7f}|"
                       f"{argp:.4f}|{mo:.4f}|{no:.8f}|{bstar:.6g}")
                for _ in range(3):
                    r = send_cmd(ser, cmd, "SAT ADD", timeout=6.0)
                    if r and "SAT ADD OK" in r:
                        break
                else:
                    fallas += 1
                print(" ", r or f"ERR {name}")
            if fallas:
                sys.exit(f"Fallaron {fallas} satélites: no se guardó nada. Apagá y prendé el "
                         "radio para recuperar los datos anteriores, y probá de nuevo.")
            r = send_cmd(ser, "SATSAVE", "SAT SAVE", timeout=6.0)
            print("Flash 0xFE8000:", r or "SIN RESPUESTA")

        info = send_cmd(ser, "SATINFO", "SAT INFO")
        print("Estado final:", info)


if __name__ == "__main__":
    main()
