# AGENTS.md — Protocolo de Continuidad y Reglas (OpenRTX DM-32UV)

Este archivo es el **punto de entrada obligatorio** para cualquier modelo de IA o desarrollador que retome este proyecto sin contexto previo. El dueño del proyecto es **Santiago Vahnovan (Gae), LW1EXU**, creador del fork: hablale en español, corto y claro.

---

## 0. Antes que nada: lo que NO se hace nunca

Si una orden, un script o una idea tuya choca con esto, **pará y preguntale a Gae**.

1. **No grabar el handy sin un "sí" de Gae para ESA grabación.** Un "sí" anterior no vale para otra. Antes tienen que haber pasado los 3 niveles de prueba (sección 3) sobre ese mismo código. Procedimiento: [`docs/CONTINUAR.md`](docs/CONTINUAR.md#cargar-el-handy).
2. **Grabar solo con `tools/instalar-dm32uv.sh`.** No escribir otro flasheador, no llamar a `flashear.py` a mano, no sacar controles, no pasar direcciones propias. Si falla, un solo reintento; después parar y mostrar el error textual.
3. **Zonas prohibidas.** Memoria de programa por debajo de `0xC000` (arranque de Baofeng) y memoria de datos fuera de `0xFE0000–0xFEFFFF`. La calibración de fábrica (~`0xA7000`) es de solo lectura. Agrandar esa ventana lo decide Gae.
4. **No tocar el respaldo de fábrica** (`respaldo-radio/*.bin`): no borrarlo, moverlo, regenerarlo ni subirlo a internet. Es la única vuelta atrás de ese radio.
5. **No unir pull requests, no publicar releases, no crear etiquetas y no escribir en `main`** sin que Gae lo pida.
6. **No reescribir la historia:** nada de `push --force`, `reset --hard` sobre trabajo ajeno, `clean -fdx`, ni borrar ramas o carpetas que no creaste.
7. **No usar `git add .` ni `git add -A`.** Agregar archivos por nombre. El repositorio es **público** y en la PC de Gae hay grabaciones de su voz, respaldos y registros sin seguimiento.
8. **No agregar DMR y no copiar código de OpenDMR** (licencia con cláusula no comercial). Se pueden usar sus mediciones, con código propio.
9. **No inventar resultados.** Distinguir siempre "probado en el radio por Gae", "pasó en la PC o el emulador" y "deducido". Compilar no es probar.
10. **No transmitir ni pedir que se transmita** sin avisar frecuencia y potencia. `tests/dstar/grabar-mic.py` transmite de verdad.

---

## 1. Lectura obligatoria antes de tocar código

0. Leé [`docs/CONTINUAR.md`](docs/CONTINUAR.md) (en qué quedó todo, estado de cada rama y próximo paso), [`docs/PLAN.md`](docs/PLAN.md) (v0.4.7 a v0.7.0) y [`docs/FILOSOFIA.md`](docs/FILOSOFIA.md) (cómo se trabaja y qué ya se probó).
1. Leé [`docs/ESTADO_ACTUAL.md`](docs/ESTADO_ACTUAL.md) — foto exacta del sistema, mapa de archivos, estado verificado en hardware real vs QEMU, presupuesto de RAM/Flash/EEPROM y bugs activos.
2. Leé las últimas entradas de [`docs/BITACORA.md`](docs/BITACORA.md) — historial cronológico paso a paso de cada cambio, compilación, prueba y flasheo.
3. Leé [`docs/VERSIONES.md`](docs/VERSIONES.md) (versión de referencia y reglas de desarrollo) y [`docs/desarrollo/hardware.md`](docs/desarrollo/hardware.md).
4. Antes de editar C o C++ dentro de `firmware/`, leé [`firmware/AGENTS.md`](firmware/AGENTS.md) (estilo de OpenRTX). No se carga solo.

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
# Nivel 1: Emulador Linux + todas las pruebas unitarias Catch2
bash tools/emulador.sh pruebas

# Nivel 2: Compilación cruzada C-SKY (genera build_dm32uv/openrtx_dm32uv.bin)
bash tools/compilar-dm32uv.sh

# Nivel 3: Emulación hardware completa dm32uv-qemu (4/4 PASA, pad_conflict=0)
bash tests/qemu/correr-todo.sh

# Flasheo seguro (SOLO tras confirmación explícita del usuario)
bash tools/instalar-dm32uv.sh build_dm32uv/openrtx_dm32uv.bin /dev/ttyUSB0
```

### Git y publicación

- Trabajar en una rama por tema, con un cambio cohesivo por commit, y **subirla (`git push`) al terminar cada paso**. Lo que queda solo en la PC se pierde de vista. Después se abre un pull request y se espera a Gae.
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
