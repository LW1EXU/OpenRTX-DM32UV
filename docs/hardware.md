# Hardware del DM-32UV

Lo que se sabe hasta ahora, con la fuente de cada dato. Se completa a medida que avanzan las fases.

Fuente principal: RadioFoundry, `docs/spec/hardware-dm32.md` (MIT, copia en `referencias/RadioFoundry/`). Abajo se
cita como **RF** con el número de sección. Ahí "(measured)" quiere decir medido en un radio real.

## Resumen

| Parte | Dato | Fuente |
|---|---|---|
| Procesador | HR_C7000: núcleo C-SKY CK803S (con DSP, `ck803se`) más módem digital | RF 1 |
| Cristales | 24 MHz del sistema; 32,768 kHz del reloj, con pila de respaldo | RF 1 |
| RAM | 288 KB (`0x00010000`–`0x00058000`) | RF 2 |
| Memoria de programa | 1 MB (JEDEC `c84014`, clase GD25Q80), mapeada en `0x03000000`, se ejecuta en el lugar (XIP) | RF 2, este radio |
| Bootloader de fábrica | `0x03000000`–`0x0300C000`. **No se toca** | RF 2 |
| Zona del firmware | Desde `0x0300C000`. El bootloader salta al primer byte: no hay cabecera ni tabla de vectores | RF 1.2, 2 |
| Memoria de datos | 16 MB por SPI0 (clase GD25Q128 / W25Q128): codeplug, voces y **calibración** | RF 10 |
| Pantalla | Clase ST7789, 240x320 **vertical**, RGB565, bus 8080 del chip (`0x12000000`) | RF 3.10, 7 |
| RF | FD6818B, bus serie por software (PTA7 reloj, PTA8 datos, PTA24 selección) | RF 5, 8 |
| Radio FM comercial | RDA5807M en PTA25/26 | RF 5 |
| Reloj (RTC) | Interno, en I2C2, dirección `0x70` | RF 3.3 |
| Chip antiduplicación | ALPU-MP en I2C0 (PTA5/6). Lo usa solo el firmware de fábrica; nosotros no | RF 14 |
| GPS | ATGM336H en UART1 a 9600; encendido con PTB12 **en bajo** | RF 12 |
| Cable | UART0. La línea que recibe del PC es **la misma que el PTT** (PTB11) | RF 6.2 |

## Cómo arranca

| Paso | Qué pasa | Fuente |
|---|---|---|
| 1 | La ROM del chip escucha el puerto serie un instante y, si nadie contesta, salta al bootloader de Baofeng | RF 1.2, 13.3 |
| 2 | El bootloader (PTT + SK1 al encender = modo actualización) arranca el PLL y salta a `0x0300C000` | RF 1.1, 13.2 |
| 3 | Lo que deja: CPU a 168 MHz, periféricos (APB) a **84 MHz**, memoria de programa en modo de 1 bit a divisor 4 (lento) | RF 1.1, 17 (measured) |
| 4 | Nuestro arranque: apagar el watchdog, poner la memoria de programa en modo quad a divisor 2 (de 3 a 6 veces más rápido), prender la caché de `0x03000000` | RF 1.1, 1.3, `platform/hrc7000/clock.c` |

Antes de cualquier reinicio por software hay que volver la memoria de programa a divisor 4. Si no, la ROM no la lee y
el radio queda apagado hasta sacarle la batería (RF 1.1, measured).

## Pines

Índice = número de pin: 0–31 banco A (PTA), 32–63 banco B (PTB), 64–95 banco C (PTC). Fuente: RF 5 y
`boards/dm32/pins.h`.

| Pin | Función | Nivel activo |
|---|---|---|
| PTA15 | Luz de la pantalla (GPIO o PWM0) | alto |
| PTA16 | Perilla de encendido | 1 = apagado |
| PTA17 | Retención de la alimentación | 1 = seguir prendido |
| PTA18 | Selección de la memoria de datos | bajo |
| PTB0 / PTB1 | LED verde / rojo | alto |
| PTB2 / PTB4 | Alimentación del receptor VHF / UHF | alto |
| PTB3 / PTB23 | Selección del PA de UHF / VHF | alto |
| PTB6 / PTB7 | Perilla giratoria B / A | — |
| PTB8 | Luz del teclado | alto |
| PTB11 | PTT (compartido con el cable) | bajo |
| PTB14 | Micrófono: 1 = camino FM, 0 = códec del chip | — |
| PTB15 | Audio: 1 = del FD6818 al parlante, 0 = al chip | — |
| PTB17–PTB20 | Columnas del teclado | bajo |
| PTB21 | Amplificador de audio | alto |
| PTC2 | Reset de la pantalla | bajo |
| PTC3–PTC6 | Pantalla: CS, RS, WR, RD | — |
| PTC7–PTC14 | Pantalla DB0–DB7. DB0–DB4 son también las filas del teclado | — |

### Teclado

Matriz de 5 filas (PTC7–11) por 4 columnas (PTB17–20). Para leer: devolver DB0–DB6 a GPIO, bajar una fila, leer las
columnas, subirla, y devolver el bus a la pantalla (RF 6.1).

| Fila \ Columna | PTB17 | PTB18 | PTB19 | PTB20 |
|---|---|---|---|---|
| PTC7 | verde | 3 | 2 | 1 |
| PTC8 | izquierda (P1) | 6 | 5 | 4 |
| PTC9 | derecha (P2) | 9 | 8 | 7 |
| PTC10 | rojo | # | 0 | * |
| PTC11 | arriba | abajo | — | — |

SK1 y SK2 bajan las columnas PTB19 y PTB20 **sin ninguna fila activa**: se leen antes de barrer la matriz (RF 6.2).
La perilla cuenta un paso por cada cambio de B (RF 6.3).

### PTT y cable

Cada bit 0 que manda el PC por el cable baja el pin del PTT. Con el cable enchufado y el PC transmitiendo, el radio
podría creer que se apretó el PTT. RadioFoundry solo acepta el PTT si no llegó ningún byte bueno en los últimos 50 ms
(RF 6.2, measured). Lo copiamos en la fase 2, antes de habilitar la transmisión.

## Pantalla

Reset: alto, 120 ms, bajo, 120 ms, alto, 120 ms. Después la secuencia de RF 7 (sleep out, porch, MADCTL `0xC0`,
16 bits por píxel, gamma, inversión **encendida**). El bus 8080: comando en `0x12000000`, dato en `+0x04`,
configuración `0x303` en `+0x10`, habilitación en `+0x28`. Los pines pasan al controlador con
`IO_DIPLEX2 &= 0xFFF80107` (RF 3.10).

El bisel tapa los bordes: unos 10 px a los costados y 5 px arriba y abajo (RF 7).

## Memoria de datos

| Rango | Contenido | Regla |
|---|---|---|
| `0x000000`–`0x0C8FFF` | Datos del radio y codeplug de fábrica (páginas de 4 KB). La **calibración** es la página cuyo último byte vale 2 | No escribir |
| `0x0C9000`–`0x6DBFFF` | Datos del radio, imagen de arranque, contactos | No escribir |
| `0x6DC000`–`0xFFFFFF` | Del firmware de fábrica, uso no documentado (grabaciones, más contactos) | Libre si no se vuelve al firmware de fábrica |

RadioFoundry usa desde `0x700000` para sus datos (RF 10.1). Para los ajustes de OpenRTX elegimos una zona ahí arriba
en el paso 5, después de mirar `respaldo-radio/data-1.bin`.

## Batería

ADC canal C (canal 2), un solo barrido. Voltios × 10 = valor / 8,32 (medido contra un tester). Llena 8,2 V; baja
6,4 V; apagado 5,5 V (RF 3.7).

## Comparación con el Ailunce HD2

El port de OpenRTX que usamos de base es del HD2 ([decisión 0005](decisiones/0005-base-port-hd2.md)).

| Parte | HD2 | DM-32UV | Qué hay que hacer |
|---|---|---|---|
| Chip | HR_C7000 (CK803S) | Igual | Nada: se comparte `platform/mcu/HR_C7000` y el chip de miosix |
| Dirección del firmware | `0x0300D000` (IAP de Dahua) | `0x0300C000` (bootloader de Baofeng) | Placa miosix nueva |
| RAM usable | `0x20000`–`0x4EFC0` (188 KB) | `0x10000`–`0x58000` (288 KB) | Placa miosix nueva |
| Relojes | El arranque arma el PLL; temporizador a 42 MHz | El bootloader ya arma el PLL; temporizador a 84 MHz | No reprogramar el PLL si ya está; `HRC7000_TIMER_HZ` por placa |
| Memoria de programa | Divisor 2 | Llega en 1 bit a divisor 4 | Modo quad a divisor 2, caché |
| Retención de alimentación | PTB13 | PTA17 (perilla en PTA16) | Cambiar en la placa |
| LED | PTB0 / PTB1 | PTB0 / PTB1 | Igual |
| Consola de depuración | UART0 a 57600 | UART0, la misma línea que el PTT | 115200; cuidado con el PTT |
| Pantalla | ST7735S 160x128 horizontal | ST7789 240x320 vertical | Driver nuevo; mismo bus. Ver memoria abajo |
| Teclado | Matriz 4x4, filas PTC7–10 | Matriz 5x4, filas PTC7–11, columnas PTB17–20 | Driver nuevo |
| RF | AT1846S por I2C | FD6818B por bus serie propio | Driver nuevo (fase 2) |
| Batería | Li-ion 2S, ADC canal 2 | Li-ion 2S, ADC canal 2 | Solo la escala |

### Memoria de la pantalla

OpenRTX dibuja en un búfer en RAM. A 240x320 en RGB565 son 150 KB de los 288 KB. El HD2 (160x128) usa 40 KB, y el
resto de su imagen ocupa unos 13 KB fijos más las pilas. Entra, pero ajustado para M17 (codec2). Plan: arrancar con
RGB565 y medir; si no alcanza, agregar a OpenRTX un búfer de colores indexados (4 u 8 bits por píxel), como hace
RadioFoundry.

## Datos de este radio

- Memoria de programa: JEDEC `c84014`.
- Respaldo de fábrica en `respaldo-radio/`, con huellas SHA256 verificadas.

## Pendiente de averiguar

- Si el bootloader de Baofeng deja el watchdog prendido (por las dudas se apaga igual).
- Cuál de los canales ADC B o C es la perilla de volumen (RF 3.7: no se sabe).
- Camino completo del audio para FM y M17 (fase 2 y 3).
