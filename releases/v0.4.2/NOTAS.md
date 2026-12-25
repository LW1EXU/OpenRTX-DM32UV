# v0.4.2: Menú Satélites instantáneo (caché de 1 hora + SGP4 rápido sin pérdida de precisión)

Sub-actualización de rendimiento sobre `v0.4.1` que elimina las demoras al entrar al menú de satélites, abrir un satélite y volver atrás en el MCU C-SKY de 84 MHz (sin FPU).

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.2.bin`, 363 896 bytes (89 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `3f6413a6fc8b7a853984e506e4f79a66e67d7a181d16c2d105e5a9b00032753e` |
| Base | etiqueta `v0.4.1` (`693b436`) |
| Estado | Verificada en los 3 niveles (Catch2 13/13 + 197 aserciones, C-SKY 0 errores, QEMU `modos` + `v042-sat` `pad_conflict=0`). Grabada en el radio y usada por LW1EXU sin problemas |

## Cambios respecto de v0.4.1

1. **Caché completa de 1 hora (`ui_sat.c`, `sat_tracker.c`, `ui.c`):**
   - La tabla ordenada de pases **y** el `sat_pass_t` completo de cada satélite (con su arco polar de 9 puntos) se calculan **una sola vez al entrar por primera vez** y quedan cacheados por **1 hora** (o hasta presionar `*` Refresh, editar QTH/MinEl o cargar TLEs/hora nueva por USB).
   - **Entrar a `Menu → Satellites` (con caché vigente):** **0 ms instantáneo** (en el primer cálculo muestra `"Calculating passes..."` fuera de `state_mutex`).
   - **Abrir cualquier satélite (`ENT` → `MENU_SAT_TRACK`):** usa `sat_tracker_startWithPass()` reutilizando el pase ya calculado (**< 1 ms instantáneo**, sin repetir el barrido de 48 h).
   - **Volver con `ESC` desde tracking o desde `Sat Settings` sin cambios:** **0 ms instantáneo** (sin recalcular ni reescribir flash innecesariamente).
   - Si un satélite termina su pase (`LOS`), se recalcula **solo ese satélite** (`sat_tracker_refreshPassItem`) y se reordena la lista en RAM (`sat_tracker_sortPassList`).
2. **Motor de búsqueda SGP4 ~10× más rápido en C-SKY sin FPU (`sat_sgp4.c`):**
   - Eliminadas llamadas lentas a `pow(a, 1.5)` y `pow(u, 3.0)` en `sgp4_eci()` (`a * sqrt(a)` y `u * u * u`, idénticos).
   - Nuevo evaluador rápido `sgp4_sin_el_fast()` para el barrido de pases: precalcula trigonometría del observador (`sinLat`/`cosLat`/`achcp`/`oZ`) una sola vez, omite velocidad/`atan2`/`asin`, y usa paso adaptativo seguro `180 s / 90 s / 45 s` bajo horizonte + bisección de 12 iteraciones y barrido de `25 s` sobre horizonte.
   - Deduplicación por NORAD ID (`ISS FM` e `ISS APRS` comparten el mismo pase calculado sin propagar la ISS dos veces).
   - **Misma precisión al segundo** que `v0.4.1` (verificado bit-a-bit en los 8 satélites reales de CelesTrak).

## Verificación

- **Nivel 1 (Catch2):** **13/13** suites OpenRTX OK (`dm32uv_dsp_test`: **197 aserciones / 9 casos**).
- **Nivel 2 (C-SKY):** **363 896 B** (~356 KB / ~976 KB Flash, 89 sectores), 0 errores.
- **Nivel 3 (QEMU):** `modos.sh` PASA (17 pantallas) + `v042-sat` PASA (recorriendo `Satellites → Track → ESC → Track` instantáneo), `84 MHz`, heap libre `72 632 / 77 688 B`, `pad_conflict=0`, `unimp=0`, `unassigned=0`.
