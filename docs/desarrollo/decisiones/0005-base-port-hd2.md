# 0005. Partir del port de OpenRTX al Ailunce HD2

Fecha: 2026-12-12. Estado: aceptada. Reemplaza a la [0002](0002-freertos.md).

## Contexto

OpenRTX tiene una rama `Ailunce-HD2` con un port al Ailunce HD2, un radio con el mismo chip que el DM-32UV
(HR_C7000, núcleo CK803S). Lo hizo fenfir y fue aceptado por los mantenedores de OpenRTX (PR #495, #498, #500).
Ya funciona en el radio real:

- Arranque sobre miosix adaptado a C-SKY (rama `hd2-miosix-port` de https://github.com/fenfir/miosix-kernel).
- Registros del HR_C7000 (`platform/mcu/HR_C7000/registers.h`), GPIO, I2C, ADC, reloj.
- Pantalla por el controlador i8080 del chip, luz de fondo, teclado matricial, perilla, GPS.
- FM: tarea de radio de OpenRTX, `OpMode_FM`, audio por el códec del HR_C7000.

Diferencias con el DM-32UV:

| | HD2 | DM-32UV |
|---|---|---|
| Pantalla | ST7735S, 160x128 | ST7789V, 240x320 |
| Chip de RF | AT1846S | FD6818B |
| Teclado, pines, batería | Propios del HD2 | Propios del DM-32UV |
| Memoria de datos | W25Q | W25Q128, con la calibración de Baofeng |

## Decisión

- El firmware del DM-32UV parte de `upstream/Ailunce-HD2` y se agrega como un objetivo nuevo,
  `platform/targets/DM-32UV`, al lado del HD2. Todo lo del chip (`platform/mcu/HR_C7000`) se comparte.
- Sistema operativo: miosix para C-SKY, de la rama `hd2-miosix-port`, en `miosix-kernel/`. Ya no se usa FreeRTOS.
- Compilador: `csky-miosix-elf` (GCC 15.2.0 con C y C++), con la receta de esa rama, variante ck803se
  ([decisión 0003](0003-entorno-linux.md)).
- La rama `Ailunce-HD2` está 172 commits atrás de `master`. Unirlas da un solo conflicto
  (`openrtx/src/rtx/OpMode_FM.cpp`). Se une cuando haga falta algo nuevo de `master`, no antes.

## Alternativas descartadas

- FreeRTOS con una capa POSIX ([0002](0002-freertos.md)): hay que escribir lo que el port del HD2 ya trae probado.
- Partir de `master` y copiar el soporte del HR_C7000: se pierde la historia y complica traer cambios del HD2.

## Consecuencias

- La fase 1 se achica: queda adaptar pantalla, teclado, pines y batería al DM-32UV.
- La fase 2 pasa a ser sobre todo el driver del FD6818B, tomando como guía RadioFoundry (MIT).
- Los cambios genéricos para el HR_C7000 que hagamos podrían servirle también al HD2.
