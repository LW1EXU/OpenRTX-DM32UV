# v0.4.3: Fix jitter GPS en Satélites (enclavamiento QTH + actualización manual con `*`)

Sub-actualización quirúrgica sobre `v0.4.2` que corrige el bug por el cual el jitter natural del receptor GPS (`ATGM336H`, pocos metros cada segundo) invalidaba la caché de pases satelitales y forzaba recálculos continuos estando en el menú.

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.3.bin`, 364 032 bytes (89 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `a16aa7b5a1566347dc1687498ab543c8fd75815675f51238c7bed04bfec08e67` |
| Base | etiqueta `v0.4.2` (`30e28bc`) |
| Estado | Niveles 1 y 2 pasados sobre este binario; el 3, sobre la compilación anterior (Catch2 13/13 + 205 aserciones, C-SKY 0 errores, QEMU `modos` + `v043-sat` `pad_conflict=0`). Grabada en el radio y usada por LW1EXU sin problemas |

## Cambios respecto de v0.4.2

1. **Caché silenciosa de GPS (`sat_store_updateGpsCache` en `sat_store.c`):** actualiza el último fix GPS en RAM **sin incrementar `storeRev`** (antes llamaba a `sat_store_setQth()` en cada micro-movimiento del GPS, rompiendo la caché).
2. **Actualización automática cada 25 minutos + enclavamiento con histéresis ~10 km (`sat_tracker.c`, `ui_sat.c`):**
   - En modo `Auto GPS`, enclava las coordenadas del fix válido para que el jitter del GPS nunca dispare recálculos mientras estás en el menú.
   - Re-toma la ubicación GPS y actualiza la tabla de pases automáticamente cada **25 minutos** (o si viajás ≥ ~10 km).
3. **Actualización GPS + pases a demanda con `*` (`ui_sat.c`):**
   - Presionar `*` en `MENU_SAT_LIST` llama a `sat_tracker_syncGpsNow()` + recalcula los pases con tu ubicación GPS exacta en el momento (`ENT:Track *:Upd GPS ESC:Back`).

## Verificación

- **Nivel 1 (Catch2):** **13/13** suites OpenRTX OK (`dm32uv_dsp_test`: **205 aserciones / 9 casos**, incluyendo prueba de histéresis contra jitter GPS y sincronización manual con `sat_tracker_syncGpsNow`).
- **Nivel 2 (C-SKY):** **364 032 B** (~356 KB / ~976 KB Flash, 89 sectores), 0 errores.
- **Nivel 3 (QEMU):** hecho sobre la compilación anterior al último ajuste (refresco cada 25 minutos), no sobre este binario. `modos.sh` PASA + `v043-sat` PASA (`84 MHz`, heap libre `72 632 / 77 688 B`, `pad_conflict=0`, `unimp=0`, `unassigned=0`).
