#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Actualiza Keplerianos (TLE), QTH manual y reloj UTC del OpenRTX DM-32UV.

Usa la consola serie del cable de programación (UART0, 115200 baud, envío
pausado de 4 bytes cada 60 ms porque comparte línea con el PTT). Los datos se
guardan exclusivamente dentro de la ventana segura 0xFE8000-0xFEFFFF.

Ejemplos:
  python3 tools/satelites-keps.py /dev/ttyUSB0 --sync-hora --celestrak
  python3 tools/satelites-keps.py /dev/ttyUSB0 --sync-hora --qth GF05tj --tle amateur.txt
"""
import argparse
import datetime
import sys
import time
import urllib.request

try:
    import serial
except ImportError:
    sys.exit("Falta pyserial. Instalalo o usá PYTHONPATH=herramientas/pydeps.")

CELESTRAK_URLS = [
    "https://celestrak.org/NORAD/elements/gp.php?GROUP=amateur&FORMAT=tle",
    "https://celestrak.org/NORAD/elements/gp.php?GROUP=stations&FORMAT=tle",
]

# Catálogo de perfiles RF amateur (NORAD ID -> lista de perfiles nombre/dl/ul/ctcss*10/flags)
# flags: 1=ENABLED, 2=APRS(ARISS), 4=RX_ONLY
SAT_PROFILES = {
    25544: [
        ("ISS FM",   437800000, 145990000,  670, 1),
        ("ISS APRS", 145825000, 145825000,    0, 3),
    ],
    27607: [("SO-50",    436795000, 145850000,  670, 1)],
    43017: [("AO-91",    145960000, 435250000,  670, 1)],
    56992: [("IO-117",   435310000, 435310000,    0, 5)],
    43678: [("PO-101",   145900000, 437500000, 1413, 1)],
    59112: [("SONATE-2", 145825000, 145825000,    0, 3)],
    44909: [("RS-44 BCN",435605000,         0,    0, 5)],
    51069: [("TEVEL-1",  436400000, 145970000,    0, 1)],
    58567: [("SO-121",   436680000, 145875000,  670, 1)],
    60246: [("SO-124",   435400000, 145900000,  670, 1)],
    24278: [("FO-29 BCN",435795000,         0,    0, 5)],
}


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
            l1, l2 = lines[i + 1], lines[i + 2]
            try:
                norad = int(l1[2:7].strip())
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
            for ln in buf.splitlines():
                if expect_prefix in ln:
                    return ln.strip()
    return None


def main():
    ap = argparse.ArgumentParser(description="Carga TLEs, QTH y hora UTC en OpenRTX DM-32UV")
    ap.add_argument("puerto", help="Puerto serie (ej. /dev/ttyUSB0 o COM6)")
    ap.add_argument("--sync-hora", action="store_true", help="Sincroniza reloj RTC en UTC")
    ap.add_argument("--qth", help="QTH manual en Maidenhead (ej. GF05tj)")
    ap.add_argument("--lat", type=float, help="Latitud manual en grados (ej. -34.6037)")
    ap.add_argument("--lon", type=float, help="Longitud manual en grados (ej. -58.3816)")
    ap.add_argument("--alt", type=int, default=25, help="Altitud en metros (default 25)")
    ap.add_argument("--celestrak", action="store_true", help="Descarga TLEs frescos de CelesTrak")
    ap.add_argument("--tle", help="Archivo TLE local")
    args = ap.parse_args()

    tles = {}
    if args.tle:
        with open(args.tle, "r", encoding="utf-8", errors="ignore") as f:
            tles.update(parse_tles(f.read()))
    if args.celestrak:
        for url in CELESTRAK_URLS:
            print(f"Descargando {url} ...")
            with urllib.request.urlopen(url, timeout=15) as resp:
                tles.update(parse_tles(resp.read().decode("utf-8", errors="ignore")))

    with serial.Serial(args.puerto, 115200, timeout=0.1) as ser:
        time.sleep(0.2)
        pong = send_cmd(ser, "PING", "BANCO PONG")
        if not pong:
            sys.exit("El handy no respondió PING. Verificá cable, puerto y que esté prendido.")
        print("Conectado:", pong)

        if args.sync_hora:
            now = datetime.datetime.now(datetime.timezone.utc)
            cmd = now.strftime("TIME %Y-%m-%d %H:%M:%S")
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
            r = send_cmd(ser, "SATCLR", "SAT CLR")
            print(" ", r)
            for norad, (name, dl, ul, ct, fl), keps in matched:
                yr, day, incl, raan, ecc, argp, mo, no, bstar = keps
                cmd = (f"SATADD {name}|{norad}|{dl}|{ul}|{ct}|{fl}|"
                       f"{yr}|{day:.6f}|{incl:.4f}|{raan:.4f}|{ecc:.7f}|"
                       f"{argp:.4f}|{mo:.4f}|{no:.8f}|{bstar:.6g}")
                r = send_cmd(ser, cmd, "SAT ADD", timeout=6.0)
                print(" ", r or f"ERR {name}")
            r = send_cmd(ser, "SATSAVE", "SAT SAVE", timeout=6.0)
            print("Flash 0xFE8000:", r or "SIN RESPUESTA")

        info = send_cmd(ser, "SATINFO", "SAT INFO")
        print("Estado final:", info)


if __name__ == "__main__":
    main()
