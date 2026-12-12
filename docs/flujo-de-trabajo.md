# Flujo de trabajo

## Repositorios

Tres repositorios git, cada uno con su historia:

| Carpeta | Qué es | Remoto |
|---|---|---|
| `OpenRTX-DM32UV/` | Documentación, scripts, pruebas, versiones publicadas | Ninguno, local |
| `firmware/` | OpenRTX con el DM-32UV agregado | `upstream` = https://github.com/OpenRTX/OpenRTX |
| `miosix-kernel/` | miosix para el HR_C7000, con la placa del DM-32UV | `upstream` = https://github.com/fenfir/miosix-kernel |

El repositorio del proyecto ignora `firmware/` y `miosix-kernel/`. Cada versión anota en sus notas el commit de los
dos.

## Versiones

Números `MAYOR.MENOR.PARCHE`:

- `0.N.x`: fase N del plan. `MENOR` sube al cerrar una fase.
- `PARCHE` sube con cada versión que se flashea en el radio.
- `1.0.0`: todas las fases cerradas.

Cada versión flasheada queda en `releases/vX.Y.Z/` con:

- `openrtx-dm32uv-vX.Y.Z.bin`
- `SHA256SUMS.txt`
- `NOTAS.md`: qué cambió, commits de `firmware/` y `miosix-kernel/`, y el resultado de la lista de chequeo

La etiqueta `vX.Y.Z` se pone en los tres repositorios. El firmware muestra su versión en la pantalla de información.

## Ramas de `firmware/`

| Rama | Para qué |
|---|---|
| `main` | Siempre compila y siempre se puede flashear. Arranca en `upstream/Ailunce-HD2` |
| `fase-N-tema` | Trabajo en curso, por ejemplo `fase-1-pantalla`. Se une a `main` cuando pasa las pruebas |
| `upstream/master`, `upstream/Ailunce-HD2` | OpenRTX original, solo lectura. Se traen sus cambios con `git merge` |

Commits: estilo de OpenRTX (`firmware/AGENTS.md`), con el módulo adelante (`drivers: ST7789V: ...`), en imperativo,
cortos.

## Pruebas

De lo barato a lo caro. Ningún cambio llega al radio sin pasar los niveles anteriores.

| Nivel | Dónde | Qué se prueba | Cómo | Cuándo |
|---|---|---|---|---|
| 1 | PC, emulador de OpenRTX | Interfaz, menús, lógica, pruebas automáticas | `tools/emulador.sh pruebas` | Cada cambio |
| 2 | PC, compilación para el DM-32UV | Compila sin advertencias; flash y RAM dentro del límite | (fase 1) | Cada cambio |
| 3 | PC, dm32uv-qemu | Arranque, pantalla, teclado, drivers que el emulador modela | (fase 1) | Cada cambio de drivers |
| 4 | Radio | [Lista de chequeo](../tests/hardware/checklist.md) | A mano | Cada versión |

## Flashear

El bootloader de fábrica (debajo de `0x0300C000`) no se toca nunca. El firmware se escribe desde ahí con el mismo
protocolo que el instalador de OpenDMR. Si una versión no arranca, se flashea la anterior desde `releases/`.

## Documentar decisiones

Cada decisión que cambie el rumbo va a `docs/decisiones/NNNN-tema.md`: contexto, decisión, alternativas
descartadas y consecuencias.
