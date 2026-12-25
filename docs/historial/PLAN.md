# Plan

Objetivo: OpenRTX en el DM-32UV con FM, M17 y D-Star, la interfaz de OpenRTX tal cual y sin DMR.

Base: el port de OpenRTX al Ailunce HD2, que tiene el mismo chip ([decisión 0005](../desarrollo/decisiones/0005-base-port-hd2.md)).

Cada fase termina con algo probado en el radio y una versión en `releases/`. No se arranca una fase sin cerrar la
anterior.

| Fase | Versión | Qué se hace | Se cierra cuando |
|---|---|---|---|
| 0. Infraestructura (cerrada) | v0.0.x | Carpetas, git, compiladores, emuladores, documentación | OpenRTX corre en el emulador de la PC y el port del HD2 compila |
| 1. Arranque | v0.1.x | Objetivo `DM-32UV` a partir del HD2: pantalla ST7789V 240x320, teclado, perilla, luz, LED, batería, reloj. Sin RF | Pasa la sección "Arranque" de la lista de chequeo en el radio |
| 2. FM | v0.2.x | Driver del FD6818B, calibración leída de la memoria de datos (sin escribirla), audio, silenciador, CTCSS/DCS, canales | Pasa "FM": recibe y transmite en baja potencia |
| 3. M17 | v0.3.x | Módem 4FSK y Codec2 (los trae OpenRTX), con el modulador por hardware del HR_C7000 como en el HD2 | Comunicado M17 de ida y vuelta con otro equipo |
| 4. D-Star | v0.4.x | Modo D-Star nuevo en OpenRTX (GMSK, encabezado, datos lentos) y el traductor de voz AMBE, aislado en su carpeta | Comunicado D-Star de ida y vuelta |
| 5. Pulido | v1.0.0 | Teclas, español, guardado de ajustes, instalador, manual | Lista de chequeo completa sin fallas |

## Fase 0: infraestructura

- [x] Carpetas del proyecto, todo local en `E:\Boludeces de Vahnovan` (nada en OneDrive)
- [x] Respaldo de fábrica copiado y verificado (`respaldo-radio/`)
- [x] Referencias: RadioFoundry y dm32uv-qemu (`referencias/`)
- [x] WSL2 + Ubuntu 26.04, con su disco en `E:\Boludeces de Vahnovan\wsl-ubuntu`
- [x] git, meson, ninja y paquetes (`tools/instalar-dependencias.sh`)
- [x] `firmware/`: clon de OpenRTX con git, remoto `upstream`
- [x] `miosix-kernel/`: miosix para C-SKY (rama `hd2-miosix-port`)
- [x] OpenRTX compilado para la PC (`tools/emulador.sh`)
- [x] Pruebas automáticas de OpenRTX en la PC: 27 de 27
- [x] Compilador `csky-miosix-elf` 15.2.0 con C y C++ (`tools/armar-compilador.sh`)
- [x] Port del HD2 compilado con ese compilador (`tools/compilar-hd2.sh`): 138 KB de programa
- [x] Ramas `main` en `firmware/` y `miosix-kernel/`, etiqueta v0.0.0 en los tres repositorios

Fase 0 cerrada el 2026-12-12.

## Fase 1: arranque

- [x] Objetivo `platform/targets/DM-32UV` a partir del HD2, con su `CMakeLists.txt` (`tools/compilar-dm32uv.sh`)
- [x] Placa nueva en miosix (`hrc7000_dm32uv`): firmware desde `0x0300C000`, el bootloader de Baofeng no se toca,
  RAM de 288 KB
- [x] Pantalla ST7789V 240x320 en el controlador i8080 del chip; solo se mandan las filas que cambian
- [x] Teclado 5x4 con SK1 y SK2, perilla por interrupción, luz de fondo por PWM y luz del teclado, LED, batería,
  reloj
- [x] Ajustes y VFO en la memoria de datos, ventana `0xFE0000`–`0xFEFFFF` elegida con el mapa de
  `respaldo-radio/data-1.bin`; el driver no puede escribir fuera de ella ([detalle](../desarrollo/hardware.md#memoria-de-datos))
- [x] Pruebas en dm32uv-qemu: arranque, teclas y perilla, ajustes guardados (`tests/qemu/correr-todo.sh`)
- [x] Instalador con el protocolo de OpenDMR: `tools/instalar-dm32uv.ps1` (y `-Original` para volver al de fábrica)
- [x] Flashear v0.1.0 en el radio y pasar la sección "Arranque" de la [lista de chequeo](../../tests/hardware/checklist.md):
  arranca, colores bien (RGB), perilla en el sentido correcto, ajustes guardados, apagado completo. Lo que no se
  revisó punto por punto (paso por clic, luces, batería, reloj) se mira con el uso.

Fase 1 cerrada el 2026-12-12 (v0.1.0).

## Fase 2: FM

1. Driver del FD6818B (`platform/drivers/baseband/`), siguiendo la interfaz `radio.h` como el AT1846S del HD2.
2. Lectura de la calibración de fábrica. Solo lectura, nunca escritura.
3. Audio: micrófono, parlante, amplificador, tonos.
4. Silenciador, CTCSS y DCS.
5. Canales: lector del codeplug de Baofeng, para seguir cargando canales con el CPS de fábrica.
6. Primera transmisión: baja potencia, carga fantasma o antena chica, frecuencia de prueba propia.

## Fase 3: M17

OpenRTX ya trae el protocolo M17 y Codec2. El HD2 ya transmite M17 con el modulador 4FSK del HR_C7000 (PR #609 de
OpenRTX, todavía no unido). Falta llevarlo al DM-32UV y verificar la recepción.

## Fase 4: D-Star

1. Clase `OpMode_DSTAR` en OpenRTX, como `OpMode_M17`.
2. Demodulador y modulador GMSK, encabezado, sincronismo, datos lentos (mensaje, indicativo).
3. Traductor de voz AMBE 3600x2400: el de OpenDMR, en `firmware/dstar/` con su licencia
   ([decisión 0004](../desarrollo/decisiones/0004-licencias.md)).
4. Menú D-Star con el estilo de los menús de M17 de OpenRTX: indicativo, URCALL, RPT1, RPT2.

## Fase 5: pulido

Mapa de teclas definitivo, traducción al español, instalador en un paso, manual de uso.

## Riesgos

| Riesgo | Qué se hace |
|---|---|
| La pantalla es más grande que la del MD-UV380 y la del HD2 (240x320 contra 160x128) | Ajustar tamaños de letra y posiciones sin cambiar el diseño |
| Codec2 o AMBE no llegan a tiempo en el CK803S | El HD2 ya codifica Codec2 en el mismo chip; OpenDMR usa AMBE en él |
| Poca RAM (288 KB) | Medir el uso en cada versión |
| Transmisión mal calibrada | Solo baja potencia hasta verificar; la calibración nunca se escribe |
| El radio no arranca con una versión | El bootloader no se toca nunca; se vuelve a flashear OpenDMR o el original desde `respaldo-radio/` |
| El port del HD2 cambia mientras trabajamos | Se trae con `git merge upstream/Ailunce-HD2` cuando convenga |
