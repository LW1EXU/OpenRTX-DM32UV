# v0.4.0: Reemplazo completo D-Star (clean-room GPLv3) + Modalidad Satélites

Gran actualización consolidada sobre `v0.3.2` que reemplaza por completo la pila anterior de D-Star por una arquitectura *clean-room* `GPL-3.0-or-later` inspirada en la calidad de OpenDMR, e incorpora la modalidad completa de trackeo de satélites con estética y filosofía OpenRTX.

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.0.bin`, 358 456 bytes (88 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `743d20fbab500463fd1e5077d9f072b2df7cbe3e3de61aa54239504f0efc702a` |
| Base | etiqueta `v0.3.2` (`fe4c672`) |
| Estado | Verificada en los 3 niveles (Catch2 13/13 + 172 aserciones DSP/SGP4, C-SKY 0 errores, QEMU `modos` + `v040-sat` `pad_conflict=0`). Grabada en el radio y usada por LW1EXU sin problemas |

## 1. D-Star 100% nuevo (*clean-room* `GPL-3.0-or-later`)

- **Eliminación total del stack anterior:** borrado `protocols/DSTAR/{air,dmr,dsp,dstar,hal,mbe}/`; preservadas únicamente las tablas estándar ISC del codebook AMBE-2400 (`dstar_ambe_tables.h`) y reubicados los helpers MIT de FFT de M17 en `codec2_fixed/`.
- **FEC y Protocolo JARL STD 7.0 (`dstar_fec.c`, `dstar_proto.c`):** Golay(24,12) y Golay(23,12) por tabla de síndromes O(1), máscara PRNG C1, interleaver 72↔49 bits, trama de silencio estándar `9E 8D 32 88 26 1A 3F 61 E8`, CRC-16 `0x8408`, **Viterbi de decisión blanda (*soft-decision*)**, slow-data TX/RX (mensajes de 20 caracteres y *late-entry* de cabecera), formateo estricto de RPT1/RPT2 en columna 8.
- **Módem GMSK 4800 bit/s BT=0.5 (`dstar_gmsk.c`, `hrc7000_dm32.cpp`):** pulso polifase BT=0.5 unificado en RF-A y RF-B, ring AF RX ampliado `1024 → 4096` muestras (512 ms) con contador de drops (`DS` por serie), demodulador 8 kHz de salida blanda con tracking adaptativo de DC/envolvente, interpolación cúbica Catmull-Rom, timing Gardner, doble polaridad y detección de EOT.
- **Vocoder AMBE-2400 desacoplado (`dstar_vocoder.c`, `dstar_codec_worker.cpp`, `OpMode_DSTAR.cpp`):** vocoder entero rápido con FFT radix-2 de 256 puntos, pitch con guarda de octava, ganancia calibrada 0 dB + realce de presencia > 1.2 kHz y PLC suave. Ejecuta en hilo dedicado `dstar_codec_worker` (`THREAD_PRIO_HIGH=2`, 10 KB stack) desacoplado de `rtx_thread` (`THREAD_PRIO_RT=3`) para cero congelamientos de UI/apagado.

## 2. Modalidad completa de Satélites (filosofía OpenRTX)

- **Propagador orbital SGP4 (`sat_sgp4.c`):** doble precisión WGS-72 / Spacetrack #3, GMST, ECI→ECEF→Az/El/Rango/Velocidad radial, Doppler RX/TX exacto y predictor de pases a 24 h con paso adaptativo y arco polar de 9 puntos.
- **Persistencia segura en Flash (`sat_store.c`, `nvmem_DM32UV.c`):** almacenada estrictamente en la mitad superior protegida `0xFE8000–0xFEFFFF` (32 KB) con CRC-16, hasta 32 satélites, `Auto GPS` con respaldo manual/último fix y 8 satélites amateur precargados (`ISS FM`, `ISS APRS`, `SO-50`, `AO-91`, `IO-117`, `PO-101`, `SONATE-2`, `RS-44 BCN`).
- **Control RF Doppler en vivo (`sat_tracker.c`, `rtx.cpp`):** resintonía RX sin cortes vía `radio_dm32uv_retuneFast()` (umbral ≥ 250 Hz), TX Doppler + subtono CTCSS automático, offset RIT manual con la perilla (±500 Hz, `0` resetea) y baliza APRS satelital (`ARISS` con `ENT`).
- **UI OpenRTX (`Menu → Satellites`, `ui_sat.c`):** lista ordenada por urgencia (`LIVE` primero, luego próximo AOS), pantalla de tracking en vivo con radar polar minimalista + arco de trayectoria + Az/El/Rango/RIT + RX/TX Doppler + CTCSS + S-Meter (`#` cambia potencia), y `Sat Settings` (Location, Manual Grid Maidenhead, Min Elev, TLE Catalog).
- **Script USB PC (`tools/satelites-keps.py`):** descarga TLEs frescos de CelesTrak (`--celestrak`) o archivo local (`--tle`), sincroniza reloj UTC (`--sync-hora`) y carga QTH manual (`--qth` / `--lat`/`--lon`) por `/dev/ttyUSB0`.

## 3. Verificación (3 niveles)

- **Nivel 1 (Catch2):** **13/13** suites OpenRTX OK (`dm32uv_dsp_test`: **172 aserciones en 9 casos** cubriendo Golay, silencio, AMBE-2400 + PLC, Viterbi soft con 20 bits corruptos, loopback GMSK BT=0.5 normal/invertido con offset DC + slow-data + EOT, SGP4, Doppler, pases 24 h, Maidenhead y `SatStore`/`SatTracker`).
- **Nivel 2 (C-SKY):** **358 456 B** (~351 KB / ~976 KB Flash), 0 errores, `_Static_assert` EEPROM OK.
- **Nivel 3 (QEMU):** `modos.sh` PASA (17 pantallas FM/M17/D-Star y menús) + verificación visual `v040-sat` (24 pantallas recorriendo `Menu → Satellites → MENU_SAT_LIST → MENU_SAT_TRACK → SETTINGS_SAT`), `OS Timer freq = 84000000 Hz`, heap libre `75 704 / 80 760 B`, `pad_conflict=0`, `unimp=0`, `unassigned=0`.
