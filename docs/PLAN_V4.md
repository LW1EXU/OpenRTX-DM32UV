# Plan v4 — Aprovechamiento Hardware DM-32UV, Potencia mW–10W y APRS RX/TX

> **Regla base mantenida:** estrictamente **3 modos de radio (FM, D-Star, M17)** — **cero DMR**. AM banda aérea y FM comercial son receptores auxiliares RX-only. Nunca se escribe `< 0xC000` ni fuera de `0xFE0000–0xFEFFFF`. Código 100% *clean-room* `GPL-3.0-or-later`.

---

## Parte 1 — Análisis completo del hardware del Baofeng DM-32UV (sin DMR)

Cruce entre lo que promete Baofeng en la ficha oficial del **DM-32UV** y lo que **realmente existe en la placa** (`HR_C7000` + `FD6818B` + `RDA5807M` + `ATGM336H` + `W25Q128` + `ST7789V` 240×320):

### A. Capacidades reales en el silicio (aprovechables sin DMR)

| Capacidad del DM-32UV | Hardware real en placa | Estado actual en OpenRTX | Qué se puede lograr |
|---|---|---|---|
| **Potencia 10 W + QRP en mW** | `DAC_DATA_B` + `UHF_PA`/`VHF_PA` + calibración fábrica `0xA7000` (5 frecuencias × L/M/H por banda) | Hoy UI limitada a `1W / 2.5W / 5W` | **9 niveles calibrados + QRP mW (`50 mW, 100 mW, 250 mW, 500 mW, 1 W, 2.5 W, 5 W, 8 W, 10 W`)**. |
| **Recepción AM Banda Aérea (108–136 MHz)** | `FD6818` soporta demodulación AM nativa (`0x47`, `0x13`, `0x4A`) | **El driver `fd6818.c` ya tiene `CONFIG_AM_RX` con AGC de 42 pasos (`-93..0 dB`)**, pero apagado (`=0`) | Habilitar recepción AM limpia en 108–136 MHz (RX-only automático o seleccionable en FM). |
| **Radio FM Comercial (65–108 MHz WFM)** | Chip dedicado **`RDA5807M`** en `PTA25`/`PTA26` (I2C bit-bang) | Sin implementar | Receptor WFM real con sintonía por perilla, presintonías, RSSI y mute automático ante tráfico en VFO. |
| **Canales NOAA Weather (162.400–162.550 MHz)** | `FD6818` cubre RX VHF completo | Manual por VFO | Acceso rápido / banco dedicado RX-only de 10 canales NOAA. |
| **GPS / BeiDou** | Módulo `ATGM336H` en UART1 (`PTB12` active-low) | Básico (lat/lon/hora/APRS) | **Grilla Maidenhead (6 chars)**, velocidad/rumbo/altitud, **SmartBeaconing** en APRS. |
| **APRS AFSK 1200 baud (TX y RX)** | TX: `FD6818` Tone1 DDS; RX: `FD6818` I/Q → `HR_C7000` ADC → `MODEM_FM_RX_AUDIO` | TX DDS listo; **RX fallaba porque `FD6818_MODE_FM` no entrega I/Q al HR_C7000** | **Fix inmediato en Bloque A** + TX Delay ampliado a **`0–1000 ms`**. |
| **Analizador de Espectro / Bandscope** | `FD6818` lee RSSI (`0x67`) en ~1 ms/paso + LCD 240×320 color | Sin implementar | Barrido en tiempo real de ±500 kHz / ±1 MHz con gráfico de barras RSSI y marcador de frecuencia. |
| **Escáner VFO / Canales + Escáner CTCSS/DCS** | `FD6818` lee ruido (`0x65`), RSSI (`0x67`) y estado de subtono (`0x0C`) | Sin implementar | Escaneo automático con pausa por señal y detección automática del subtono de un repetidor. |
| **TOT, BCL, VOX y Beeps reales** | `HR_C7000` entrega `hd2mic_getPeakLevel()` (VOX) y `MODEM_PROMPT_FIFO` (beeps) | `platform_beepStart()` hoy está vacío; sin TOT ni BCL | **TOT** (protege el PA a 10 W), **BCL** (bloqueo canal ocupado), **VOX** y **Key/Roger Beep** por parlante. |
| **16 MB Flash SPI NOR (`W25Q128`)** | SPI0 (`PTA18`), lectura rápida | Solo 64 KB para settings/VFO (`0xFE0000–0xFEFFFF`) | Lector **solo lectura** de canales/zonas FM del codeplug de fábrica Baofeng (hasta 4000 canales). |

### B. Cosas de fábrica que NO aplican / NO existen en hardware
- **DMR Tier I/II, SMS DMR, Encriptación AES/ARC4, 50.000 contactos DMR:** excluidos por definición del proyecto.
- **Detector de caída (fall detection):** no hay acelerómetro físico en el DM-32UV (en stock es un temporizador de inactividad).
- **Linterna LED física:** no hay LED dedicado (solo se podría ofrecer una pantalla blanca al 100% de brillo si interesa).
- **Chip `ALPU-MP` (I2C0):** solo anti-clon del firmware original.

---

## Parte 2 — Plan v4 (organizado en bloques ejecutables)

### Bloque A — Prioridad inmediata (pedido directo + diagnóstico en campo)

#### A1. Arreglar el decodificador de APRS RX desde la ruta de hardware
- **Causa raíz confirmada en v3:** en `OpMode_FM`, el `FD6818` se configuraba en `FD6818_MODE_FM`, modo en el que el chip demodula FM internamente hacia su pin de audio analógico y **no entrega I/Q al ADC baseband del `HR_C7000`** (`MODEM_FM_RX_AUDIO` no recibía señal RF real o quedaba cortado por `FM_BANDWIDTH=0x4F` y `SPK_SOURCE=1`).
- **Solución limpia (probada en arquitectura HR_C7000, idéntica a la ruta que ya funciona en M17 y D-Star):**
  1. En [radio_DM32UV.cpp](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/platform/drivers/baseband/radio_DM32UV.cpp): cuando `currentMode == OPMODE_FM && rtxConfig->aprsEn`:
     - Poner `FD6818` en **`FD6818_MODE_DMR`** con ancho **`bw_fm_25k`** (o `bw_fm_12k5` si el canal es angosto) para que entregue I/Q directo al `HR_C7000`.
     - Configurar `HR_C7000` en discriminador plano (`FM_BANDWIDTH = 0x00u`, `FM_DEV_COEF = 0x40A25u` / `0x40A20u`) con `SYS_INTERP_FM_RX` activo (`hrc7000_dm32_afrx_tap_fm(true)`).
     - Enrutar el audio del parlante cuando abre el squelch a través del **DAC interno del `HR_C7000`** (`SPK_SOURCE = 0`, `AUDIO_CONTROL_FM_PLAY` activado solo cuando `sqlOpen`, `AMP_EN = 1`) — así escuchás el paquete/voz en el parlante **al mismo tiempo** que el demodulador Bell 202 recibe el discriminador plano sin degradación ni corte por `SPK_SOURCE=1`.
     - Cuando `APRS En = Off`, vuelve a `FD6818_MODE_FM` + `SPK_SOURCE=1` tradicional.
  2. En [aprs.c](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/openrtx/src/protocols/APRS/aprs.c) y [ui_menu.c](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/openrtx/src/ui/default/ui_menu.c): agregar métrica en vivo **`LVL:<nivel>`** (amplitud AC media del discriminador) junto a `AF: F: E:` en `Menu → APRS` cuando no hay paquetes aún, para verificar de un vistazo en el handy que entra señal real (`~20` portadora limpia, `~1800–3500` paquete AFSK).
  3. Validar con pruebas unitarias en [dm32uv_dsp_test.cpp](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/tests/unit/dm32uv_dsp_test.cpp) (señal plana, con de-énfasis, amplitud baja/alta, offset DC, desviación ±1.5..±4 kHz).

#### A2. Ampliar APRS TX Delay hasta 1 segundo (`0–1000 ms`)
- En [settings.h](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/openrtx/include/core/settings.h) (`uint16_t aprs_tx_delay_ms`, sin cambiar tamaño de `settings_t`), [ui.c](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/openrtx/src/ui/default/ui.c) y [aprs.c](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/openrtx/src/protocols/APRS/aprs.c):
  - Subir tope de `500 ms` a **`1000 ms`** (pasos de `25 ms` o `50 ms`, ej. `0, 50, 100, ..., 1000 ms`).
  - Verificar que `nrziBuf` (`512` bytes = `4096` bits) soporte con holgura 1000 ms de flags (`150 flags × 8 = 1200 bits`) + trama máxima (`~256 B = 2048 bits` + bit-stuffing ≈ `3600 bits < 4096 bits`) → ampliar `nrziBuf` a `640` bytes (`5120` bits) y `nbits` cap a `5120` para cero riesgo de truncamiento.

#### A3. Más rangos de potencia: desde mínimo en mW (QRP) hasta 10 W
- Escala completa en `mW` (`state.channel.power`, sin tocar `settings_t` ni EEPROM):
  - **`50 mW`** → `0.62 × p.low` (ultra-QRP / hotspot en escritorio)
  - **`100 mW`** → `0.70 × p.low` (QRP hotspot)
  - **`250 mW`** → `0.80 × p.low` (QRP)
  - **`500 mW`** → `bf_cal_power_level(hz, 0)` (`0.90 × p.low`, `very_low` calibrado)
  - **`1 W`** → `bf_cal_power_level(hz, 1)` (`p.low` calibrado de fábrica)
  - **`2.5 W`** → `bf_cal_power_level(hz, 2)`
  - **`5 W`** → `bf_cal_power_level(hz, 4)` (`p.mid` calibrado de fábrica)
  - **`8 W`** → `bf_cal_power_level(hz, 6)`
  - **`10 W`** → `bf_cal_power_level(hz, 8)` (`p.high` máximo calibrado de fábrica — nunca supera el límite calibrado del PA)
- Archivos:
  - [radio_DM32UV.cpp](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/platform/drivers/baseband/radio_DM32UV.cpp): actualizar `powerToDrive(hz, mw)` para mapear los 9 niveles + cálculo calibrado de `50/100/250 mW` desde `bf_cal_power()`.
  - [ui.c](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/openrtx/src/ui/default/ui.c): ciclar los 9 niveles en el botón rápido de potencia (Macro Menu `#` → tecla `4` / menú Radio).
  - [ui_main.c](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV-firmware/openrtx/src/ui/default/ui_main.c): formatear limpio **`50mW` / `100mW` / `250mW` / `500mW` / `1W` / `2.5W` / `5W` / `8W` / `10W`** en VFO principal, Dual Watch y Macro Menu (y mostrar valor DAC actual en `Menu → Info` para calibración/diagnóstico con vatímetro).

---

### Bloque B — Seguridad RF y utilidades esenciales (recomendado incluir en v4)

1. **TOT (Time-Out Timer) configurable (`Off / 30s / 60s / 120s / 180s / 300s`, default `180s`):** fundamental al habilitar **10 W** para evitar recalentar el PA por PTT trabado accidentalmente; corta TX con aviso visual en pantalla hasta soltar PTT.
2. **BCL (Busy Channel Lockout) opcional (`Off / On`):** impide pisar una estación activa si el squelch está abierto.
3. **Beeps reales por parlante (`Key Beep` + `Roger Beep`):** implementar `platform_beepStart()` / tono corto por `MODEM_PROMPT_FIFO` (solo cuando no hay stream de voz digital activo, usando el driver seguro de 16 muestras).
4. **GPS enriquecido:** mostrar **grilla Maidenhead de 6 caracteres** (ej. `GF05tj`), altitud y velocidad en `Menu → GPS`, más opción de **SmartBeaconing** en APRS.

---

### Bloque C — Aprovechamiento avanzado del silicio DM-32UV (v4.1 / v5, elegible ahora o en segunda iteración)

1. **AM Banda Aérea (108–136 MHz, RX-only):** activar `CONFIG_AM_RX = 1` en `fd6818.c` (ya implementado con AGC de 42 pasos!) y ampliar el rango RX permitido en `hwconfig.c` / UI para sintonizar `108–136 MHz` en modo AM automático + banco rápido **NOAA (162.400–162.550 MHz)**.
2. **Radio FM Comercial `RDA5807M` (65–108 MHz WFM):** driver I2C bit-bang (`PTA25`/`PTA26`) + pantalla `Menu → FM Radio` con sintonía por perilla y presintonías.
3. **Analizador de Espectro / Bandscope en vivo (240×320 color)** + **Escáner VFO / CTCSS-DCS**: barrido rápido sobre el `FD6818` dibujando barras de RSSI en tiempo real y detector automático de subtonos.
4. **VOX manos libres** (umbral + retardo sobre `hd2mic_getPeakLevel()`) y **lector solo-lectura de canales FM del codeplug de fábrica** en flash `W25Q128`.

---

## Parte 3 — Infraestructura de continuidad (ya creada)

Para que cualquier modelo de IA retome el proyecto sin contexto y sin perder el hilo:
- [AGENTS.md](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV/AGENTS.md) (y puntero en [AGENTS.md raíz](file:///home/guillev/BaofengDM-32UV/AGENTS.md)): protocolo de entrada obligatorio, reglas innegociables y comandos de los 3 niveles.
- [docs/ESTADO_ACTUAL.md](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV/docs/ESTADO_ACTUAL.md): foto viva del firmware (RAM, Flash, mapa de archivos, estado por módulo y bugs activos).
- [docs/BITACORA.md](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV/docs/BITACORA.md): historial secuencial paso a paso (`PASO #001`..`#006`, append-only).
- [tools/registrar-paso.sh](file:///home/guillev/BaofengDM-32UV/OpenRTX-DM32UV/tools/registrar-paso.sh): script ejecutable que registra cada paso con fecha, rama/commit, tamaño/SHA-256 del binario y próximo paso automáticamente.

---

## Verificación obligatoria para cada bloque implementado
1. `bash tools/emulador.sh pruebas` → **100% OK** (agregando tests unitarios de los nuevos rangos de potencia mW..10W, APRS TX Delay 1000 ms, APRS RX y TOT).
2. `bash tools/compilar-dm32uv.sh` → **0 errores**, `_Static_assert` de `settings_t <= 254` OK.
3. `bash tests/qemu/correr-todo.sh` → **4/4 PASA**, `pad_conflict=0`, monitoreo de heap libre.
4. Registrar cada paso con `tools/registrar-paso.sh` y actualizar `docs/ESTADO_ACTUAL.md`.

---

### Pregunta antes de arrancar ejecución
¿Querés que arranquemos ahora con **Bloque A + Bloque B** (APRS RX por ruta I/Q + TX Delay 0–1000 ms + Potencias 50 mW..10 W + TOT/BCL/Beeps/Maidenhead) y dejemos **Bloque C** (AM Banda Aérea + Radio FM RDA5807M + Bandscope/Escáner) para la etapa siguiente, o querés incluir algo del Bloque C (por ejemplo **AM Banda Aérea**, que ya tiene el driver casi listo) directamente en v4?
