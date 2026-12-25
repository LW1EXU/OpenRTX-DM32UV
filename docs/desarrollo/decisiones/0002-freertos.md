# 0002. FreeRTOS en vez de miosix

Fecha: 2026-12-12. Estado: **reemplazada** por la [0005](0005-base-port-hd2.md): miosix ya existe para el HR_C7000.

## Contexto

OpenRTX corre sobre miosix en los radios ARM y sobre Linux (pthreads) en el emulador. Miosix solo existe para ARM. El
CK803S del DM-32UV es C-SKY. FreeRTOS ya funciona en este chip: lo usan OpenDMR (licencia MIT, `src/freertos`) y
RadioFoundry (MIT, `platform/hrc7000`).

## Decisión

Usar FreeRTOS con el port para CK803 y agregar una capa POSIX mínima con lo que OpenRTX usa del sistema: hilos,
mutex, variables de condición, demoras y reloj.

## Alternativas descartadas

- Portar miosix a C-SKY: un sistema operativo entero por portar.
- Zephyr: no tiene soporte para C-SKY.

## Consecuencias

- Hay que listar las llamadas de OpenRTX al sistema y cubrirlas todas en la capa POSIX.
- El resto de OpenRTX no cambia.
