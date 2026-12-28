# v0.5.0: qué falta y cómo seguir

Trabajo **pausado** por pedido de LW1EXU el 27/12/2026. No retomarlo ni unir el PR 11 sin que lo pida.

LW1EXU aprobó el boceto de las pantallas y el orden: menús primero y después canales, escáner y escuchados. Los detalles
técnicos de abajo son propuesta nuestra, sin programar ni probar. También es propuesta empezar por escuchados.

## Hecho (PR 11, rama `claude/project-thread-9rc9cx`, commit `7de4b74`)

Menús en español, menú rápido, pantalla principal, satélites revisados, batería estable al transmitir, iconos de teclas y
créditos. Nada de esto se probó en el radio. Lista de prueba: `tests/hardware/checklist.md`, "Satélites y batería (v0.5.0)".

## Unión con `prueba-conjunta`

Resuelta y guardada como parche en
[`union-v0.5.0/no-grabar-union-con-conjunta.patch`](union-v0.5.0/no-grabar-union-con-conjunta.patch). Va sobre
`prueba-conjunta`, commit `0fa9934`. **Es una guía para resolver choques: no se graba en el radio.** Para verla, en una
carpeta aparte y con la ruta completa del parche:

```bash
git worktree add ../OpenRTX-union 0fa9934
cd ../OpenRTX-union
git apply --index /ruta/completa/no-grabar-union-con-conjunta.patch
```

- 17/17 pruebas unitarias, C-SKY compila (388 408 B). Emulador: arranque, teclas y modos pasan.
- `ajustes.sh` falló en 3 de 5 vueltas. Era un problema de la prueba, que también pasaba con la v0.4.6, y ya se corrigió
  (`DM32_LENTO=2`). **Falta repetirla con esta unión:** hasta que pase, el nivel 3 no está cumplido y no se graba el radio.
- No va en el PR 11, porque arrastraría los PR 6 a 10. Cuando la v0.4.7 esté en `main`, unir `main` a la rama y usar
  el parche de guía.

Choques al unir y cómo quedaron:

| Archivo | Qué se conserva |
|---|---|
| `sat_tracker.c` | La búsqueda de pases de la 0.5.0, sin candado. Reintento cada 600 s: las dos ramas lo tenían. `sat_tracker_getElevation` reemplaza a `sat_tracker_refreshLook`, con `sat_tracker_clockToJd` |
| `threads.c` | `sat_tracker_tick` fuera de `state_mutex`, más `smartBeacon_t` de la conjunta |
| `ui.c`, `ui_sat.c` | Restaurar satélites pide una segunda pulsación, no una larga. Se adaptó `dm32uv_rtx_test.cpp` |
| `ui_menu.c` | Lógica de `Auto` de la conjunta, textos en español: `Pitido RX` (Alarma, Agudo, Normal, No), `Sin GPS`, `DIRECTO` |
| `settings.h` | `dstar_standby` usa 2 bits libres. El tamaño no cambia |
| `rtx.cpp`, `gps.c` | Se unen solos. Quedan los dos cambios |

**Volver a una versión anterior:** el catálogo de satélites sigue en formato 2, así que las versiones desde la v0.4.1 lo
leen y no se pierden los satélites ni la ubicación.

## 1. Canales y zonas

Estado: las pantallas de bancos, canales y contactos existen en `ui.c` (`MENU_BANK`, `MENU_CHANNEL`, `MENU_CONTACTS`), pero
el radio usa `cps_io_stub.c`, que no guarda nada. Por eso hoy están ocultas.

1. **Memoria.** Decidir el lugar antes de programar. La ventana permitida es `0xFE0000–0xFEFFFF`: los primeros 32 KB son
   ajustes (EEPROM emulada) y los otros 32 KB, desde `0xFE8000`, son de satélites. Medir cuánto ocupa el catálogo y usar
   solo sectores de 4 KB que queden libres ahí. **No ampliar la ventana sin permiso de LW1EXU.**
2. **Formato propio, con versión y CRC.** No usar `channel_t` tal cual: tiene campos de DMR y no tiene RPT1, RPT2 ni
   URCALL. Campos: nombre, RX, TX, modo (FM, D-Star, M17), ancho, potencia, tonos, solo recepción, zona y saltear en el
   escáner; en D-Star, UR, RPT1 y RPT2; en M17, destino y CAN.
3. **Grabado seguro.** Dos copias alternadas con número de secuencia, para que un corte de energía no borre la lista.
4. **Funciones `cps_*`** para el DM-32UV, en lugar del stub, que respeten las comprobaciones de `nvmem_DM32UV.c`.
5. **Pantallas.** Guardar el VFO como canal, elegir zona, elegir canal, editar nombre, borrar con confirmación.
6. **Carga desde la PC** con una planilla CSV, siguiendo el protocolo de `tools/satelites-keps.py`.
7. **Pruebas.** Ida y vuelta de cada campo, CRC roto, corte a mitad del grabado, lista llena, y `comparar-flash.py`.

## 2. Escáner

1. Va en `rtx.cpp`, no en la interfaz: reutilizar la lógica de doble escucha (`tuneDualWatchVfo`, `dwHoldUntil`).
2. Dos modos: canales de la zona y rango de VFO con el paso elegido. En los modos digitales hace falta más tiempo por
   canal que en FM; la doble escucha usa 180 ms en FM y 380 ms en digital.
3. Se detiene con señal y sigue unos segundos después de que termina. Una tecla saltea el canal.
4. El PTT corta el escáner y nunca transmite en un canal de solo recepción. Pasar siempre por `updateTxDisable()`.
5. No funciona junto con doble escucha, satélites ni ahorro de batería: apagarlos mientras escanea.
6. Tecla `6` del menú rápido, reservada para esto. La búsqueda del subtono de una repetidora va después.

## 3. Últimos escuchados

1. Lista circular en RAM de unas 20 estaciones: indicativo, modo, hora, mensaje y reflector o repetidora. Sin grabarla.
2. Se carga al terminar cada recepción D-Star o M17. Si la estación ya está, sube al primer lugar.
3. Pantalla de lista y de detalle. Una tecla prepara la respuesta (UR en D-Star, destino en M17) y se puede deshacer.
4. Definir desde qué tecla se abre. En el menú rápido, `6` queda para el escáner.
5. Es lo más chico y no toca la memoria: conviene empezar por acá.

## Cuidados

- La pila de `ui_thread` es de 4 KB y `rtx_thread` no admite buffers grandes: usar memoria estática.
- `sizeof(struct recHeader) + sizeof(settings_t)` tiene que ser 254 como máximo.
- No reordenar `stringsTable_t`. No agregar DMR.
- Todo texto nuevo en español, y al pie los iconos de las teclas, no colores.
