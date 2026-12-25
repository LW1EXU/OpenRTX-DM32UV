# v0.3.2: Fixes de estabilidad base + retune rápido sin cortes

Base limpia sobre `v0.3.1` que corrige deuda técnica de estabilidad RTOS/RF/UI y agrega el retune en vivo sin cortes del FD6818 como cimiento del seguimiento Doppler satelital (`v0.5.0`).

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.3.2.bin`, 310 432 bytes (76 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `1eba6ccd90c78262eb5aae721664b23eff72a5486a887fbbb033c8add35607d0` |
| Base | etiqueta `v0.3.1` (`f03b289`) |
| Estado | Verificada (Catch2 13/13, C-SKY 0 errores, QEMU `pad_conflict=0`). Grabada en el radio y usada por LW1EXU sin problemas |

## Cambios respecto de v0.3.1

1. **Fix `rxSleeping` en `radio_DM32UV.cpp`:** `wakeFdIfSleeping()` despierta explícitamente al FD6818 (`fd6818_rx_sleep(&fd, false, ...)`) antes de pasar a RX/TX/APRS/IDLE si estaba en `RX Save`, evitando que el transceptor quede dormido con la bandera baja.
2. **Retune rápido en vivo (`fd6818_set_freq_live` + `radio_dm32uv_retuneFast`):** actualiza solo `FD6818_REG_FREQ_LO`/`FREQ_HI` dentro de la misma banda sin ciclar `0x30` por `IDLE` ni cortar audio/squelch (preparación para Doppler continuo en `v0.5.0`).
3. **Limpieza de `dstarOk`/`lsfOk` al cambiar de modo (`rtx.cpp`):** al salir de D-Star o M17 durante una llamada activa ya no quedan bloqueados Dual Watch, BCL ni el indicador de recepción.
4. **Cola de eventos de UI protegida con mutex (`ui.c` + `threads.c`):** serializa productores (`main_thread` y `ui_thread`), fusiona `EVENT_STATUS` redundantes y drena hasta 8 eventos por vuelta (sin teclas perdidas ni saltos de cursor).

## Verificación

- Nivel 1 (Catch2): **13/13 OK**.
- Nivel 2 (C-SKY): **310 432 B** (0 errores, `_Static_assert` EEPROM OK).
- Nivel 3 (QEMU): `modos` PASA (17 pantallas FM/M17/D-Star y menús), `arranque`/`teclas`/perilla verificados a 84 MHz, heap libre `92 088 / 97 144 B`, `pad_conflict=0`, `unimp=0`, `unassigned=0` (nota: con la CPU host en `powersave` a 864 MHz los timeouts cortos de 10 s requieren ventana extendida).
