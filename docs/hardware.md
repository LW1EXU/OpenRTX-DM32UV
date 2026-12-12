# Hardware del DM-32UV

Lo que se sabe hasta ahora, con la fuente de cada dato. Se completa a medida que avanzan las fases.

| Parte | Dato | Fuente |
|---|---|---|
| Procesador | HR_C7000: núcleo C-SKY CK803S más módem digital | OpenDMR, dm32uv-qemu |
| RAM | 288 KB (`0x00010000`–`0x00058000`), pila al final | OpenDMR `src/ckcpu.ld` |
| Memoria de programa | 25Q16, 1 MB, mapeada en `0x03000000` | OpenDMR `src/ckcpu.ld` |
| Bootloader de fábrica | `0x03000000`–`0x0300C000`. **No se toca** | OpenDMR |
| Zona del firmware | `0x0300C000`, hasta 976 KB (`0xF4000`) | OpenDMR `src/ckcpu.ld` |
| Memoria de datos | W25Q128, 16 MB por SPI: codeplug, voces y **calibración** | OpenDMR, dm32uv-qemu |
| Pantalla | ST7789V, 240x320 a color, bus 8080 paralelo | dm32uv-qemu `hw/display/dm32_lcd.c` |
| RF | FD6818B | dm32uv-qemu `hw/misc/dm32_fd6818.c` |
| Radio FM comercial | RDA5807M, por I2C hecho por software | dm32uv-qemu |
| Reloj | En I2C2 | dm32uv-qemu |
| Chip antiduplicación | ALPU-MP, I2C por software en GPIOA 5 y 6. El firmware de fábrica lo verifica al arrancar | dm32uv-qemu |
| Teclado | 0–9, `*`, `#`, verde, rojo, arriba, abajo, SK1, SK2, PTT, perilla. Con SK1 apretado no se lee la columna 2-5-8-0; con SK2, la 1-4-7-`*` | OpenDMR `keymap.c` |
| Cable | Serie (CH340 en este equipo), 250000 baudios, unos 21 KB/s | Respaldo del 2026-12-12 |

## Comparación con el Ailunce HD2

El port de OpenRTX que usamos de base es del HD2 ([decisión 0005](decisiones/0005-base-port-hd2.md)).

| Parte | HD2 | DM-32UV | Qué hay que hacer |
|---|---|---|---|
| Chip | HR_C7000 (CK803S) | HR_C7000 (CK803S) | Nada: se comparte `platform/mcu/HR_C7000` |
| Pantalla | ST7735S 160x128, i8080 del chip | ST7789V 240x320, i8080 del chip | Driver nuevo; mismo bus |
| RF | AT1846S por I2C | FD6818B | Driver nuevo (fase 2) |
| Radio FM comercial | RDA5802E | RDA5807M | No se usa por ahora |
| Teclado | Matriz 4x4 más laterales y perilla | Ver tabla de arriba | Mapa nuevo |
| Batería | Li-ion 2S, ADC canal 2 | Por averiguar | Ajustar |

## Datos de este radio

- Memoria de programa: JEDEC `c84014`.
- Respaldo de fábrica en `respaldo-radio/`, con huellas SHA256 verificadas.

## Pendiente de averiguar

- Frecuencia del CK803S y de los periféricos.
- Pines de cada periférico (se toman de RadioFoundry `boards/` y `platform/hrc7000`).
- Dirección y formato de la calibración en la memoria de datos.
- Camino del audio: ADC del micrófono, DAC, amplificador.
