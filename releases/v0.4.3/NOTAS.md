# v0.4.3: Fix jitter GPS en Satélites (enclavamiento QTH + actualización manual con `*`)

Sub-actualización quirúrgica sobre `v0.4.2` que corrige el bug por el cual el jitter natural del receptor GPS (`ATGM336H`, pocos metros cada segundo) invalidaba la caché de pases satelitales y forzaba recálculos continuos estando en el menú.

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.3.bin`, 364 032 bytes (89 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `83f3469532b242095c1e2e78359dffb7d5e0c81b45fd587e8284b938584f6e04` |
| Base | etiqueta `v0.4.2` (`30e28bc`) |
| Estado | Verificada en los 3 niveles (Catch2 13/13 + 205 aserciones, C-SKY 0 errores, QEMU `modos` + `v043-sat` `pad_conflict=0`); pendiente flasheo |

## Cambios respecto de v0.4.2

1. **Caché silenciosa de GPS (`sat_store_updateGpsCache` en `sat_store.c`):** actualiza el último fix GPS en RAM **sin incrementar `storeRev`** (antes llamaba a `sat_store_setQth()` en cada micro-movimiento del GPS, rompiendo la caché de 1 hora).
2. **Enclavamiento (*latch*) con histéresis de ~10 km (`sat_tracker.c`):**
   - En modo `Auto GPS`, fija las coordenadas al recibir el primer fix válido y las mantiene quietas mientras te muevas dentro de ~10 km (`0.1°`, donde el desplazamiento sobre un satélite a >400 km es despreciable, `< 1 s`).
   - Solo re-enclava automáticamente si viajás ≥ ~10 km o cuando vos lo pedís explícitamente.
3. **Actualización GPS + pases a demanda con `*` (`ui_sat.c`):**
   - Presionar `*` en `MENU_SAT_LIST` llama a `sat_tracker_syncGpsNow()` + recalcula los pases con tu ubicación GPS exacta del momento (pie actualizado a `ENT:Track *:Upd GPS ESC:Back`).

## Verificación

- **Nivel 1 (Catch2):** **13/13** suites OpenRTX OK (`dm32uv_dsp_test`: **205 aserciones / 9 casos**, incluyendo prueba de histéresis contra jitter GPS y sincronización manual con `sat_tracker_syncGpsNow`).
- **Nivel 2 (C-SKY):** **364 032 B** (~356 KB / ~976 KB Flash, 89 sectores), 0 errores.
- **Nivel 3 (QEMU):** `modos.sh` PASA + `v043-sat` PASA (`84 MHz`, heap libre `72 632 / 77 688 B`, `pad_conflict=0`, `unimp=0`, `unassigned=0`).
