# Plan v5 — OpenRTX DM-32UV: APRS RX robusto + herramientas que explotan el hardware

**Estado:** APROBADO por el usuario (2026-12-13). Agregado: banco de pruebas M17 y D-Star RX/TX (Bloque G).
**Punto de partida:** v4 en campo (FM, M17 y D-Star "perfectos"; APRS TX perfecto; APRS RX "no decodifica").
**Equipo ahora:** build de diagnóstico `diag-afcap v2` (sha `ecaa4ece…`). Hay que volver a una build normal (ver A1).

Este plan nace de experimentos hechos hoy en PC, emulador y en el handy. Cada bloque dice qué
se midió, qué se propone y cómo se verifica.

---

## 0. Qué se midió hoy (evidencia)

| # | Experimento | Resultado |
|---|---|---|
| E1 | **Banco APRS en PC** (`tools/banco-aprs/`): el `aprs.c` real del firmware contra un canal simulado (ruido FM triangular, SNR en banda, twist, error de reloj, DC, nivel). | El algoritmo **no está roto**: 60/60 hasta SNR 8 dB con twist 0..+4 dB; tolera ±1 % de reloj, DC y niveles de pico de 150. Umbral: ~6 dB (twist 0), **~8 dB con twist +7,5 dB**, se cae con +10 dB. |
| E2 | **Captura real** del discriminador (build diag, volcado por UART0 → `captura-af.py`). | Las muestras llegan bien: s16 big-endian correcto, nivel sano (AFSK RMS ~8900; ruido sin portadora ~7800), sin recorte. Twist real medido de las balizas de prueba: **−1 a +7,5 dB**. |
| E3 | **Prueba controlada de 10 balizas** (LU8DQ-7 → handy, a corta distancia). | El firmware decodificó **18 paquetes en 3 min** (las balizas + copias de digipeaters), todas aparecieron en Last Heard. **Con señal fuerte, APRS RX funciona ~100 %.** |
| E4 | Mejoras "de libro" probadas en banco (`demod2.c`): BPF previo, AGC por tono, PLL de 2 velocidades, corrección de 1 bit, 8 slicers hasta +12 dB. | **Ninguna mejora** al demod actual (algunas empeoran). El demod actual está cerca del límite de un detector FSK no coherente. La ganancia real tiene que venir de otro lado (ver A4). |
| E5 | Error de reloj de 2,4 % (lo que sugería la tasa medida de ~8190 Hz). | Cuesta **1–2 dB** en el umbral. La medición de tasa de la diag está sesgada por el volcado: **no es concluyente** (ver A2). |
| E6 | Continuidad de muestras. | En 3 de 30 capturas la tasa cayó a ~7100 Hz: **se pierde ~13 % de muestras** en algunos tramos. Un paquete que cae ahí se pierde (ver A3). |
| E7 | Verificación de 3 niveles. | Catch2 13/13, C-SKY OK, QEMU 4/4 (build normal y diag). La compilación C-SKY estaba **rota en el monorepo** (caché CMake del repo viejo): corregido. |

**Conclusión honesta:** el "no decodifica" de v4 no se reprodujo hoy con señal fuerte: el mismo código
de decodificación funciona. Lo que sí está probado es que (a) con señales débiles o con mucho twist el
margen es chico, (b) hay pérdidas de muestras intermitentes y (c) no sabemos todavía la tasa de muestreo exacta.
A1 aclara si v4 tenía algo distinto.

---

## Bloque A — APRS RX robusto (prioridad 1)

| Paso | Qué | Verificación |
|---|---|---|
| **A1** | Volver a una build normal (v4 + fixes de herramientas) y repetir la prueba de 10 balizas **sin** diag. Si falla ahí y no en diag → buscar la diferencia (temporización del hilo RTX). | Prueba de campo: X/10 en Last Heard + contador `D:` nuevo en pantalla. |
| **A2** | Medir la tasa de muestreo real: el otro equipo transmite un **tono fijo de 1000 Hz** 5 s; la diag mide la frecuencia con precisión de 0,1 %. Si ≠ 8000 Hz, corregir el paso de bit del PLL (constante) en APRS (y revisar M17/D-Star). | `captura-af.py` reporta la frecuencia; banco con el error medido. |
| **A3** | **Pérdida de muestras:** contador de medias-páginas descartadas en la ISR (`afrxDrops`) visible en `Menu → APRS`; ring de 1024 → 4096 muestras (512 ms, +6 KB RAM); averiguar quién bloquea el hilo RTX > 128 ms (sospechosos: baliza/SmartBeacon propia, `radio_enableRx()` repetido por cambios de config que resetea el ring). | `afrxDrops = 0` en 10 min de escucha; QEMU 4/4. |
| **A4** | **Demod independiente del twist:** probar en banco un discriminador de frecuencia sobre el audio (fase de la señal analítica / cruces por cero, con limitador), que no depende de la amplitud relativa de los tonos. Adoptar **solo si gana ≥ 2 dB** con twist +7,5 dB sin perder con twist 0. Si gana, correrlo **en paralelo** con el actual (CPU de sobra: 168 MHz). | Tabla del banco antes/después + regresión con las capturas reales (corpus). |
| **A5** | **Corpus de regresión:** guardar en `tests/aprs-corpus/` las capturas reales que decodifican (y las débiles que no) y agregar un test Catch2 que exige que sigan decodificando. Juntar capturas de **estaciones lejanas** (red real) para medir el caso débil. | Nuevo test Catch2 `[aprs][corpus]`. |
| **A6** | **Squelch en modo APRS I/Q:** verificar que el squelch por ruido del FD6818 sigue siendo válido con `FD6818_MODE_DMR` (afecta solo al parlante, no a la decodificación). Si no, usar la energía fuera de banda del discriminador (3–4 kHz) como squelch. | Prueba de campo: el parlante abre/cierra con portadora. |
| **A7** | **UX de recepción:** aviso en pantalla principal al recibir (indicativo + distancia/rumbo, 3 s) + beep opcional; contador de paquetes `D:` y "hace X min" en Last Heard; vista del paquete crudo. | Capturas QEMU sin solapes. |

## Bloque B — APRS completo

- **B1 Mensajería APRS** (RX de mensajes dirigidos a mi indicativo con ACK automático; TX de mensajes cortos desde el teclado con reintentos).
- **B2 Digipeater fill-in opcional** (WIDE1-1, con anti-duplicados de 30 s), apagado por defecto.
- **B3 Objetos/ítems y estado** visibles en Last Heard.
- Nota de hardware: **no es posible un TNC KISS por el cable** (la línea RX de UART0 es la del PTT; solo hay TX). Sí se puede **exportar** lo recibido por UART0 en formato TNC2 para registro en PC.

## Bloque C — M17 (aprovechar la CPU sin tocar lo que ya anda)

- **C1 Calidad de enlace en pantalla:** métrica del Viterbi suave por trama → barra de calidad / BER estimado en RX (dato que ya calcula el decoder).
- **C2 GNSS recibido** (META GNSS del LSF): mostrar distancia y rumbo al corresponsal, y cargarlo en una lista "Last Heard M17".
- **C3 Last Heard M17/D-Star** unificado (indicativo, modo, hora, calidad, posición si hay).
- **C4 Cadena de micrófono de TX M17** igual a la de D-Star (HPF 236 Hz + AGC Q8 ya probados en D-Star) — opcional, A/B en campo porque hoy TX es "perfecto".
- **C5 SMS / modo paquete M17** (TX/RX de texto corto), si el tiempo alcanza.

## Bloque D — D-Star

- **D1 DPRS** (GPS por datos lentos): TX de posición desde el GPS interno y RX hacia la lista de posiciones.
- **D2 Calidad de enlace** (errores corregidos en encabezado/voz) en pantalla.
- **D3** Mostrar el mensaje de texto recibido (ya se decodifica) en la pantalla principal.

## Bloque E — Herramientas que explotan el hardware

| Herramienta | Hardware que usa | Idea |
|---|---|---|
| **E1 Analizador de banda (band scope)** | FD6818: PLL + RSSI (reg. 0x67) | Barrido de ±N canales alrededor de la frecuencia, gráfico de barras RSSI en la pantalla 240×320. |
| **E2 Scanner** de VFO y memorias con prioridad | FD6818 + squelch | Barrido con detención por portadora; prioridad a un canal. |
| **E3 Buscador de CTCSS/DCS** | Detector de tonos del FD6818 | Identifica el subtono del repetidor recibido. |
| **E4 Captura AF permanente** | HR_C7000 RX RAM + UART0 | La diag de hoy convertida en `Menu → Herramientas → Captura AF` (disparo manual), para seguir diagnosticando sin builds especiales. |
| **E5 Radio FM comercial** | RDA5807M (PTA25/26) | Pendiente desde v4 (C2). |
| **E6 Registro por UART0** | consola TX | Log de eventos (RX APRS en TNC2, llamadas M17/D-Star, RSSI) para PC. |

## Bloque F — Calidad y mantenimiento

- `tools/banco-aprs` + corpus en la verificación de nivel 1.
- Limpiar los avisos `-Wstringop-truncation` (aprs.c, ui.c).
- Documentar en `hardware.md` lo aprendido hoy (formato y niveles de `MODEM_FM_RX_AUDIO`, consola UART0).

---

## Orden propuesto y qué necesito de vos

1. **A1 + A2 + A3** (1 build normal con contadores + 1 prueba de tono de 1 kHz + 10 balizas). Te pido: el tono y las balizas.
2. **A4 + A5** (trabajo en PC; te pido escuchar la red ~30 min con la herramienta de captura para juntar estaciones lejanas).
3. **A6 + A7**, después **C1–C3** y **D1–D3**.
4. **E1–E4**, después **B1–B2**, **C4–C5**, **E5–E6**.

Reglas de siempre: sin DMR, nada debajo de `0xC000`, datos solo en `0xFE0000–0xFEFFFF`,
3 niveles de verificación antes de cada flasheo y tu confirmación explícita para flashear.
