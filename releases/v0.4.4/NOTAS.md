# v0.4.4: Mejor audio al transmitir en D-Star

**Fecha:** 2026-12-25  
**Binario:** `openrtx-dm32uv-v0.4.4.bin` (`365 608 B`, 90 sectores de flash)  
**SHA-256:** `321b15f8d4c59a2b9b323ce21227dd1fec80c9b6a8a61b9343f56e70c68fc462`  
**Base:** `v0.4.3`  
**Estado:** Grabada en el radio y usada por LW1EXU sin problemas

## Qué corrige `v0.4.4` (Calidad de audio TX D-Star AMBE-2400)

Diagnosticado sobre banco de audio real en vivo (DM-32UV OpenRTX TX → Icom ID-51a hardware AMBE-3000 y hotspot WPSD duplex con 0.0% BER, `maxUs = 4000 µs`):

1. **Calibración exacta 0 dB de ganancia AMBE-2400 (`dstar_vocoder.c`):**
   - Corregido el offset de potencia FFT→`logAmp` Q11 de `+2540` al valor exacto **`+1736`** y eliminado el boost artificial de agudos (`+4.5 dB`), que empujaban el `59.4%` de las tramas contra el techo `b[2] = 62` y hacían oscilar el predictor de ganancia a 25 Hz (trémolo metálico).
   - Compensación de ancho de banda equivalente (ENBW, `-3 dB`) en bandas *unvoiced* antes de deshacer `noise_gain`, evitando sobre-amplificación de soplidos/fricativas (`'sss'`).
   - Piso espectral relativo (`-30 dB` bajo el pico de la trama) para que los bits DCT (`prba24`/`prba58`) se concentren en los formantes audibles.
2. **Detector de sonoridad multibanda MBE real (`b[1]`):**
   - Reemplazado el criterio `bandPeak/bandTot >= 48%` (que fallaba por encima de 1 kHz por la dispersión de 3 bins de la ventana Hamming) por contraste **lóbulo armónico (±1 bin alrededor de `k·w0`) vs valle inter-armónico** por cuartil de 1 kHz con histéresis temporal anti-chattering.
   - En voz real humana: bandas sonoras promedio sube de `1.78/8` a `3.46/8` (y en vocal fija `125 Hz`: `6/8` estables en el 100% de las tramas, 0% flip-flop).
3. **Estabilidad de pitch (`b[0]`) y hangover de silencio (`b[0] = 124`):**
   - Selección de picos locales verdaderos con sesgo anti-formante para lags cortos (`< 16`), guarda de octava ajustada (`95%` en vez de `85%`) y continuidad ampliada (`±4` lags), eliminando saltos de octava de 1 trama.
   - Hangover de silencio de **120 ms (6 tramas)** antes de emitir `b[0] = 124`, evitando que pausas breves u oclusivas reseteen `decGamma = 0` en receptores AMBE-3000 (fade-in lento de 80 ms).
4. **Micrófono TX (`dstar_codec_worker.cpp`):**
   - Bajado el HPF de micrófono de **236 Hz → 79 Hz** (`* 241 >> 8`), preservando intacta la fundamental de voz masculina (`95–160 Hz`).
   - AGC controlado por **RMS real** (objetivo `RMS ≈ 3400`, guarda de pico `<= 15000`), centrando la voz en la zona dulce de AMBE-2400 (`b[2] ≈ 45..57`, saturación en `b[2] >= 62` reducida de `59.4%` a `0.9%` sobre voz real).

## Verificación (3 niveles)

- **Nivel 1 (Catch2 Linux):** `13/13 OK` (`dm32uv_dsp_test`: **242 assertions en 9 test cases**, incluyendo nueva suite de regresión AMBE-2400 sobre vocal estable 125 Hz, fricativa `'sss'` y hangover de silencio) + prueba auditiva en Linux sobre voz real.
- **Nivel 2 (Compilación C-SKY):** `365 608 B` (`text=356 696`, `data=8 912`, `bss=206 984`), `0` errores.
- **Nivel 3 (Humo QEMU):** `bash tests/qemu/modos.sh` **PASA** (`18` pantallas, `pad_conflict=0`, `unimp=0`, `Available heap 72632 / 77688 B`).
