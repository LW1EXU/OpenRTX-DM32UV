# AGENTS.md — Protocolo de Continuidad y Reglas (OpenRTX DM-32UV)

Este archivo es el **punto de entrada obligatorio** para cualquier modelo de IA o desarrollador que retome este proyecto sin contexto previo.

---

## 1. Lectura obligatoria antes de tocar código

1. Leé primero [`docs/ESTADO_ACTUAL.md`](docs/ESTADO_ACTUAL.md) — foto exacta del sistema, mapa de archivos, estado verificado en hardware real vs QEMU, presupuesto de RAM/Flash/EEPROM y bugs activos.
2. Leé las últimas entradas de [`docs/BITACORA.md`](docs/BITACORA.md) — historial cronológico paso a paso de cada cambio, compilación, prueba y flasheo.
3. Leé [`docs/VERSIONES.md`](docs/VERSIONES.md) (versión de referencia y reglas de desarrollo) y [`docs/desarrollo/hardware.md`](docs/desarrollo/hardware.md).

---

## 2. Reglas de seguridad e ingeniería (INNEGOCIABLES)

1. **Solo 3 modos de radio:** **FM**, **D-Star** y **M17** (APRS corre sobre FM; AM banda aérea / WFM comercial son recepción RX-only). **Nunca agregar DMR.**
2. **Memoria de programa (`< 0xC000`):** el bootloader de Baofeng vive en `0x000000–0x00BFFF`. **NUNCA** escribir ni borrar por debajo de `0x00C000`.
3. **Memoria de datos (`W25Q128` 16 MB):** **NUNCA** escribir ni borrar fuera de la ventana protegida `0xFE0000–0xFEFFFF` (`nvmem_DM32UV.c` lo bloquea por software). La calibración de fábrica (~`0xA7000`) es estrictamente **solo lectura**.
4. **Licencia limpia (`GPL-3.0-or-later`):** nunca copiar/pegar código fuente de `va3bpf/OpenDMR` (tiene cláusula 4 no-comercial). Usar solo conocimiento de registros de hardware y algoritmos estándar escritos en *clean-room*.
5. **Restricciones de ABI / EEPROM de OpenRTX:**
   - **Nunca** reordenar entradas existentes de `stringsTable_t` en `openrtx/include/ui/ui_strings.h`.
   - Mantener `sizeof(struct recHeader) + sizeof(settings_t) <= 254` (`_Static_assert` en `nvmem_DM32UV.c`).
6. **Flasheo:** **NUNCA** flashear al hardware real sin confirmación explícita del usuario y sin pasar antes los **3 niveles de verificación**.
7. **Estabilidad en RTOS (Miosix v3, CK803S):**
   - Nunca agregar esperas infinitas (`while(...)` sin timeout, `IRQglobalIrqUnlockAndWait` sin `TimedWait`, ni `pthread_cond_wait` sin condición de salida).
   - Nunca apilar buffers grandes en el stack de `rtx_thread` (prioridad `THREAD_PRIO_RT = 3`, stack actual 8 KB).
   - Todo recurso compartido entre `rtx_thread`, `ui_thread`, `main_thread` y `codecThread` debe estar sincronizado con mutex o atómicos, y `main_thread` debe poder detectar el apagado con la perilla de forma *lock-free*.

---

## 3. Topología del repositorio único y comandos estándar

```
OpenRTX-DM32UV/                 # Monorepo unificado [rama: main]
├── firmware/                   # Código OpenRTX + drivers DM-32UV (FM, M17, D-Star, APRS, GPS, AM Airband)
├── miosix-kernel/              # Kernel Miosix v3 C-SKY (placa hrc7000_dm32uv)
├── tools/                      # Compilación, emulador, flasheador seguro y registrar-paso.sh
├── tests/                      # Suite automática dm32uv-qemu y checklist de hardware
├── docs/                       # instalar.md, manual.md, ESTADO_ACTUAL.md, BITACORA.md, desarrollo/, historial/
└── releases/                   # Binarios verificados (.bin), SHA256SUMS.txt, capturas y NOTAS.md
```

Los comandos se corren desde la raíz del repositorio.

### Comandos de verificación (los 3 niveles obligatorios antes de flashear)
```bash
# Nivel 1: Emulador Linux + 13 pruebas unitarias Catch2
bash tools/emulador.sh pruebas

# Nivel 2: Compilación cruzada C-SKY (genera build_dm32uv/openrtx_dm32uv.bin)
bash tools/compilar-dm32uv.sh

# Nivel 3: Emulación hardware completa dm32uv-qemu (4/4 PASA, pad_conflict=0)
bash tests/qemu/correr-todo.sh

# Flasheo seguro (SOLO tras confirmación explícita del usuario)
bash tools/instalar-dm32uv.sh build_dm32uv/openrtx_dm32uv.bin /dev/ttyUSB0
```

### Git y publicación

- Los commits, etiquetas y releases van **solo a nombre del usuario de GitHub `LW1EXU`** (`81482983+LW1EXU@users.noreply.github.com`), sin herramientas de IA como autoras ni en `Co-Authored-By`. Los avisos de copyright de terceros no se tocan.
- Hay **un solo repositorio**: este. No crear repositorios aparte para `firmware/` ni `miosix-kernel/`.
- Para publicar una versión: [`docs/desarrollo/publicar.md`](docs/desarrollo/publicar.md).

---

## 4. Protocolo obligatorio de registro paso a paso

**Después de cada hito** (edición significativa, fix, corrida de pruebas, flasheo o reporte de campo del usuario), el agente **DEBE**:

1. Registrar el paso en `docs/BITACORA.md` ejecutando:
   ```bash
   bash tools/registrar-paso.sh \
     --tipo CODE|BUILD|TEST|FLASH|CAMPO|PLAN \
     --version vX.Y \
     --titulo "Resumen corto" \
     --detalle "Qué se hizo, causa raíz y decisiones técnicas" \
     --archivos "lista de archivos tocados" \
     --verificacion "Catch2 / C-SKY / QEMU / campo" \
     --siguiente "Próximo paso exacto para continuar"
   ```
2. Actualizar [`docs/ESTADO_ACTUAL.md`](docs/ESTADO_ACTUAL.md) si cambió el estado de alguna funcionalidad, el tamaño del binario, el heap libre o la lista de pendientes.

Con esto, si una sesión se queda sin tokens o cambia de modelo, el siguiente agente retoma exactamente en el punto donde se dejó sin perder contexto ni repetir errores ya resueltos.
