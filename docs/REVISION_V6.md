# Revisión v6 — Fase 0A: revisión completa del código (DM-32UV)

Alcance: los 134 archivos (~55 000 líneas) que compila `build_dm32uv`. Las
partes genéricas de Miosix (FAT32, littlefs, planificadores alternativos) se
toman como probadas upstream; se revisa todo lo específico del chip y la placa.

Gravedad: **A** = causa probable de un síntoma reportado; **B** = error real
sin síntoma confirmado; **C** = mejora o prolijidad.

## Hallazgos

### UI / teclado (síntoma 1: teclas que no responden, cursor que se traba y después salta)

| # | Grav. | Dónde | Hallazgo | Arreglo propuesto |
|---|---|---|---|---|
| U1 | A | `core/threads.c` `create_threads` | El hilo de UI se crea sin prioridad (queda en la más baja). `rtx` corre en RT (3) en bucle continuo; el codec y el reproductor D-Star, en HIGH (2). Si los de arriba consumen CPU, la UI no corre. | Medir la CPU por hilo; subir la UI a HIGH o garantizar que `rtx` ceda la CPU. |
| U2 | A | `keyboard_DM32UV.cpp` + `input.c` | Las teclas se leen una vez por vuelta de la UI (cada 25 ms + render); la perilla la cuenta una interrupción (cola de 8 pasos). Con la UI frenada, las teclas cortas se pierden y los pasos de la perilla se acumulan y se ejecutan juntos después: es exactamente el síntoma reportado. | Escaneo del teclado en un hilo o timer propio con cola, independiente del render; y que la UI no se frene (U1). |
| U3 | A | `ui.c` `ui_pushEvent` | La cola de eventos la escriben dos hilos (main: estado cada 100 ms; UI: teclas) sin exclusión: carrera sobre `evQueue_wrPos`, en la que un evento puede pisar a otro (se pierde una tecla). | Proteger con sección crítica o con un mutex corto. |
| U4 | B | `ui.c` `ui_updateFSM` | Se procesa un solo evento por vuelta. Con la cola de 16 llena de eventos de estado (UI frenada), las teclas nuevas se descartan (`return false`). | Procesar todos los eventos pendientes por vuelta y no encolar un evento de estado si ya hay uno. |
| U5 | C | `ST7789V_DM32UV.c` | El render manda byte a byte con una espera activa entre bytes (~30-40 ms una pantalla completa, a medir). | Medir; evaluar envío por palabras o DMA. |

### Radio / modos

| # | Grav. | Dónde | Hallazgo | Arreglo propuesto |
|---|---|---|---|---|
| R1 | B | `rtx.cpp` `rtx_task` | El ritmo del hilo RT depende de que cada `OpMode::update` duerma; no hay un mínimo garantizado. | Cota de CPU: sleep mínimo por vuelta si `update` no durmió. |
| R2 | B | `radio_DM32UV.cpp` APRS DDS | La transmisión de bits por DDS es espera activa en el hilo RT durante todo el paquete (0,5-1,2 s): la UI queda congelada mientras dura. | Temporizar por timer o FM-RAM (ver Fase 4). |

### Herramientas de diagnóstico

| # | Grav. | Dónde | Hallazgo | Arreglo |
|---|---|---|---|---|
| D1 | A | `afcap_diag.cpp` (builds diag) | El volcado de captura (~32 KB por UART con polling, ~2,8 s) se hacía desde el hilo `rtx` (prioridad máxima): congelaba la UI y la radio cada vez que se disparaba (inicio de llamada D-Star, preámbulo APRS, enganche M17 incluso falso, cada ~10 s en M17). El usuario venía probando builds diag desde la diag v1: parte de las trabas y saltos de cursor vienen de acá. | **Aplicado:** un único hilo escritor de prioridad 0 maneja la UART; los hilos de radio solo marcan el pedido; la captura se congela mientras se envía. Se agregó el monitor `SYS` (CPU libre, atraso de UI, render, eventos perdidos, vuelta de rtx) cada 2 s. |

(continúa)
