# OpenRTX-DM32UV

OpenRTX en el Baofeng DM-32UV, con FM, M17 y D-Star. Sin DMR.

La interfaz es la de OpenRTX original, sin cambios de diseño. La base es el port de OpenRTX al Ailunce HD2, que
usa el mismo chip (HR_C7000); el trabajo es agregar el DM-32UV como radio nuevo y sumar D-Star
([decisión 0005](docs/decisiones/0005-base-port-hd2.md)).

> Proyecto personal. Por las licencias de lo que usa ([decisión 0004](docs/decisiones/0004-licencias.md)), el
> firmware con D-Star no se puede publicar.

## Estado

v0.1.0 en el radio: OpenRTX arranca con su interfaz (pantalla, teclado, perilla, luz, batería, reloj, ajustes
guardados), todavía sin recibir ni transmitir. Fase 1 cerrada; la próxima es FM. Ver [docs/PLAN.md](docs/PLAN.md).

## Carpetas

Todo está en `E:\Boludeces de Vahnovan`, en local:

| Carpeta | Qué hay |
|---|---|
| `OpenRTX-DM32UV/firmware/` | OpenRTX con el DM-32UV agregado (repositorio git propio) |
| `OpenRTX-DM32UV/miosix-kernel/` | Sistema operativo miosix para el HR_C7000 (repositorio git propio) |
| `OpenRTX-DM32UV/referencias/` | Código de otros proyectos, solo para consultar ([origen](referencias/ORIGEN.md)) |
| `OpenRTX-DM32UV/tools/` | Scripts para instalar, compilar, flashear y probar |
| `OpenRTX-DM32UV/tests/` | Pruebas en la PC y la lista de chequeo del radio |
| `OpenRTX-DM32UV/releases/` | Cada versión publicada: `.bin`, huella SHA256 y notas |
| `OpenRTX-DM32UV/docs/` | Plan, mapa del hardware, decisiones, flujo de trabajo |
| `OpenRTX-DM32UV/respaldo-radio/` | Respaldo de fábrica del radio. **No borrar nunca** ([detalle](respaldo-radio/LEEME.md)) |
| `wsl-ubuntu/` | Disco de Ubuntu (WSL2), donde se compila |

## Uso rápido

Desde PowerShell en Windows:

| Para | Comando |
|---|---|
| Abrir OpenRTX en la PC | `wsl -d Ubuntu --cd ~ bash -l OpenRTX-DM32UV/tools/emulador.sh` |
| Correr las pruebas automáticas | `wsl -d Ubuntu --cd ~ bash -l OpenRTX-DM32UV/tools/emulador.sh pruebas` |
| Compilar para el DM-32UV | `wsl -d Ubuntu --cd ~ bash -l OpenRTX-DM32UV/tools/compilar-dm32uv.sh` |
| Probar en el emulador del DM-32UV | `wsl -d Ubuntu --cd ~ bash -l OpenRTX-DM32UV/tests/qemu/correr-todo.sh` |
| Flashear el radio | `powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1` ([detalle](docs/flujo-de-trabajo.md#flashear)) |
| Volver al firmware de fábrica | `powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1 -Original` |
| Instalar todo en una PC nueva | Ver [decisión 0003](docs/decisiones/0003-entorno-linux.md) |

## Documentos

- [Plan por fases](docs/PLAN.md)
- [Seguir en otra PC](docs/otra-pc.md)
- [Flujo de trabajo: repositorios, versiones, ramas y pruebas](docs/flujo-de-trabajo.md)
- [Lo que se sabe del hardware](docs/hardware.md)
- [Decisiones tomadas](docs/decisiones/)
- [Lista de chequeo en el radio](tests/hardware/checklist.md)
- [Registro de cambios](CHANGELOG.md)
