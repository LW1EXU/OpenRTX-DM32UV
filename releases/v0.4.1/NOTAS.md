# v0.4.1: Precisión SGP4 (Vallado mm), orden estricto de pases y cuenta regresiva en vivo

Sub-actualización quirúrgica sobre `v0.4.0` enfocada en los dos puntos reportados tras la primera prueba de la interfaz de Satélites: precisión real del cálculo de pases/tiempos y ordenamiento estricto por próximo pase recibible.

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.1.bin`, 360 304 bytes (88 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `6ccfd7dfbcc992c94ab88ac74401aa7db0b34aa61d18d701faf7fd472f5eb9ca` |
| Base | etiqueta `v0.4.0` (`05de9ee`) |
| Estado | Verificada en los 3 niveles (Catch2 13/13 + 197 aserciones, C-SKY 0 errores, QEMU `modos` + `v041-sat` `pad_conflict=0`). Grabada en el radio y usada por LW1EXU sin problemas |

## Cambios respecto de v0.4.0

1. **Corrección SGP4 (`A3OVK2`, `sat_sgp4.c`):** corregido signo y magnitud de `A3OVK2 = -J3 / CK2 = +0.00469013944` (antes `-0.002348`). Validado contra el vector oficial AIAA/Vallado `#00005` con precisión sub-milimétrica (`0.000001 km` en `t = 0` y `t = 360 min`).
2. **Predictor de pases reconstruido (`sat_predict_next_pass`, `sat_sgp4.c`):**
   - Eliminado el salto adaptativo de `300 s` que podía saltear pases cortos de baja elevación; reemplazado por paso seguro `30 s / 60 s / 120 s`.
   - Bisección de horizonte ampliada a 12 iteraciones (`< 0.01 s` de precisión en AOS/LOS) y barrido completo desde el verdadero `curAos` cada `20 s` (hasta 120 min para MEO como `IO-117`) + refinamiento de pico TCA cada `4 s`.
   - Recuperación correcta de pases en curso incluso cuando el satélite ya pasó su pico y está descendiendo por debajo de `minEl`.
   - Guarda anti-divergencia (`|tsince| <= 365 d` y semieje `0.9 < a < 100 ER`) si el reloj RTC todavía no fue sincronizado (`NO RTC!` en rojo + aviso `Sync UTC: GPS / USB / Clock`).
3. **Ordenamiento cronológico estricto + refresco y cuenta regresiva en vivo (`sat_tracker.c`, `ui_sat.c`):**
   - Búsqueda ampliada a **48 horas** para que ningún satélite amateur caiga innecesariamente en `>24h`.
   - Orden estricto en `MENU_SAT_LIST`: primero satélites **en pase activo ahora (`LIVE MM:SS el'`)** por mayor elevación, luego los próximos pases recibibles en orden estrictamente ascendente de **`aosJd`** (el que antes pasa para ser recibido primero, y así sucesivamente), con desempate determinista por `maxEl` y nombre.
   - Cuenta regresiva en vivo cada segundo en `MENU_SAT_LIST` (`MM:SS` bajo 1 hora, `XhYm` sobre 1 hora) con reordenamiento automático al cruzar AOS/LOS o al recibir TLE/QTH nuevos por USB (`sat_store_revision()`).
   - Ventana horaria local **`Pass HH:MM-HH:MM (Xm)`** (convertida según `utc_timezone`) en la pantalla de tracking `MENU_SAT_TRACK`.
4. **TLEs reales de CelesTrak precargados (`sat_store.c`, `tools/satelites-keps.py`):**
   - Reemplazados los keplerianos sintéticos de `v0.4.0` por TLEs reales de CelesTrak (época `2026.358`) para los 8 satélites por defecto, corregido el NORAD de `IO-117` (`56992 → 53109`), y migración automática de `SAT_STORE_VERSION 1 → 2` preservando el `QTH` y `MinEl` ya guardados por el usuario.

## Verificación

- **Nivel 1 (Catch2):** **13/13** suites OpenRTX OK (`dm32uv_dsp_test`: **197 aserciones / 9 casos**, incluyendo round-trip `sat_jd_to_datetime`, recuperación de pase en descenso y ordenamiento cronológico estricto de los 8 satélites reales).
- **Nivel 2 (C-SKY):** **360 304 B** (~352 KB / ~976 KB Flash, 88 sectores), 0 errores.
- **Nivel 3 (QEMU):** `modos.sh` PASA (23 pantallas FM/M17/D-Star) + `v041-sat` PASA (`84 MHz`, heap libre `74 680 / 79 736 B`, `pad_conflict=0`, `unimp=0`, `unassigned=0`).
