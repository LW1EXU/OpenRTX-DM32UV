# v0.3.0 (iteración v4): Monorepo único + APRS RX I/Q + Potencias 50 mW..10 W + TOT/BCL + Maidenhead + AM Banda Aérea

Release unificado en **un solo repositorio** (`OpenRTX-DM32UV`, sin submódulos) que consolida todas las mejoras desde `v0.2.0-alpha.1` hasta **v4** (estabilidad RTOS completa, APRS RX/TX mejorado, 9 niveles de potencia calibrados, seguridad de TX, GPS Maidenhead y recepción AM Banda Aérea 108–136 MHz).

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.3.0.bin`, 305 120 bytes (75 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `4b3f37cbed70aa103f6f35b1676630d17225e87c42c1d0ad9f6ad993f475d181` |
| Repositorio | Monorepo único `LW1EXU/OpenRTX-DM32UV` (`firmware/` + `miosix-kernel/` integrados) |
| Compilador | `csky-miosix-elf` 15.2.0 (`ck803se`, soft-float) |
| Memoria | 298 KB de programa de 976 KB; heap libre al arrancar 93 112 de 98 168 bytes; EEPROM `198 / 254 B` |

## Qué incluye (acumulado desde `v0.2.0-alpha.1`)

- **Estabilidad RTOS (v3):** 12 fixes críticos (shadow `AUDIO_CONTROL` + timeout 100 ms en `hd2mic_sync`, race `codec_stop`/`pthread_join`, stack `rtx_thread` 8 KB, mutex `audio_path`, timeouts en FM-RAM/FIFO, filtro BREAK UART0 en PTT y apagado *lock-free* con perilla).
- **APRS RX + TX (v2–v4):**
  - **RX:** ruta I/Q directa `FD6818_MODE_DMR` → ADC RF `HR_C7000` → discriminador plano 8 kHz (`MODEM_FM_RX_AUDIO`, `FM_BANDWIDTH=0x00`), audio al parlante por DAC interno (`SPK_SOURCE=0`, `AUDIO_CONTROL_FM_PLAY`), `rxSleep` bloqueado durante APRS y telemetría en vivo `AF: <muestras> L:<nivelAC> F:<flags> E:<err>` en `Menu → APRS`.
  - **TX:** modulación limpia por hardware DDS Tone1 del FD6818 (`0x70`/`0x71`, mic mute `0x30=0xC3FA`) a 1200 baud exactos, `TX Delay` `0..1000 ms` (`nrziBuf[640]`, 5120 bits) y **SmartBeaconing** automático.
- **9 niveles de potencia calibrados (`50 mW .. 10 W`):** `50 mW`, `100 mW`, `250 mW`, `500 mW`, `1 W`, `2.5 W`, `5 W`, `8 W`, `10 W` vía `bf_cal_power` + `bf_cal_power_level(0..8)` (`Macro 6` y `Settings → Radio → Power`) + lectura `PA DAC` en `Menu → Info`.
- **TOT, BCL y Beeps:** TOT (`Off / 30s / 60s / 120s / 180s / 300s`, default `180s`), Busy Channel Lockout con banner rojo + alerta 600 Hz, Key Beep y Roger Beep por bloques FIFO de 16 muestras.
- **M17 y D-Star:** motores M17 `FM-RAM` wideband y `HW 4FSK` con polaridad TX/RX independiente, `SoftDemod8k` + `SoftViterbi`; D-Star AMBE 2400 con AGC TX Q8 + PLC RX; menú de reflectores M17 y D-Star en equipo (`[#]`).
- **GPS `ATGM336H`:** NMEA UART1, sincronización RTC y **locator Maidenhead 6 caracteres** (`Grid: GF05tj`) en `Menu → GPS`.
- **AM Banda Aérea (108–136 MHz, solo RX):** `CONFIG_AM_RX=1` activo con AGC de 42 pasos, badge `AM AIR [RX]`, `Settings → Radio → AM Airband` (`Auto / FM / AM`), TX bloqueado fuera de bandas de radioaficionados.
- **UI 240×320 y Dual Watch:** tipografía grande, S-Meter y barra de volumen abajo, despertar de pantalla con perilla y Dual Watch VFO A/B (`Macro 0`).

## Verificación

- **Nivel 1 (PC Linux / Catch2):** **13/13 OK** (incluye APRS 1000 ms, Maidenhead `GF05tj`/`JJ00aa` y `afLevel`).
- **Nivel 2 (DM-32UV C-SKY):** 305 120 bytes (`0` errores), `CONFIG_AM_RX=1` activo.
- **Nivel 3 (`dm32uv-qemu`):** **4/4 PASA** (`arranque`, `teclas`, `ajustes`, `modos`), `pad_conflict=0`, `93 112 B` heap libre (`emulador-teclas.png`, `emulador-modos.png`).
- **Flasheo en hardware real:** 2026-12-13 13:32 por `/dev/ttyUSB0`, **75/75 sectores** escritos desde `0xC000` y comparados idénticos en 23 s. Bootloader intacto.

## Cómo instalar

```bash
bash tools/instalar-dm32uv.sh releases/v0.3.0/openrtx-dm32uv-v0.3.0.bin
```
