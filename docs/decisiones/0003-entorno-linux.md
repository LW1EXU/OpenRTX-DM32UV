# 0003. Compilar en Linux (WSL2)

Fecha: 2026-12-12. Estado: aceptada.

## Contexto

- OpenRTX tiene partes en C++ (la pila M17, entre otras).
- El compilador C-SKY de OpenDMR para Windows solo compila C: no tiene `cc1plus`.
- El compilador que usa el port del HD2 (`csky-miosix-elf`, [decisión 0005](0005-base-port-hd2.md)) se arma en Linux.
- El emulador de OpenRTX (objetivo `linux`) necesita POSIX y SDL2. dm32uv-qemu también se compila en Linux.
- Windows (Control de aplicaciones) bloquea los programas nuevos sin firma, como el `git.exe` de MSYS2.

## Decisión

Todo se compila en WSL2 con Ubuntu 26.04:

| Qué | Dónde |
|---|---|
| Disco de Ubuntu | `E:\Boludeces de Vahnovan\wsl-ubuntu\ext4.vhdx` (movido de C: con `wsl --manage Ubuntu --move`) |
| Proyecto | `E:\Boludeces de Vahnovan\OpenRTX-DM32UV`, visto desde Ubuntu como `~/OpenRTX-DM32UV` (enlace a `/mnt/e/...`) |
| Compilador `csky-miosix-elf` | `~/toolchains/csky-miosix-elf-se`, armado con `tools/armar-compilador.sh` |
| Paquetes de Ubuntu | `tools/instalar-dependencias.sh` |
| Emulador de OpenRTX | `tools/emulador.sh`; la ventana aparece en Windows gracias a WSLg |

El compilador se arma en `~/build` y no en `/mnt/e` porque la receta de miosix no admite espacios en la ruta.

## Alternativas descartadas

- Seguir en Windows con MSYS2: no hay compilador C-SKY con C++ y Windows bloquea los programas sin firma.
- Reescribir en C las partes C++ de OpenRTX: se pierde la posibilidad de traer mejoras de OpenRTX original.

## Consecuencias

- El proyecto queda todo en local, nada en OneDrive (pedido del usuario, 2026-12-12).
- Desde Ubuntu, los archivos de `/mnt/e` se leen más lento que los propios de Linux. Si la compilación se hace
  pesada, las carpetas `build*` pueden ir dentro de Ubuntu.
- Los scripts de `tools/` se corren desde Windows con `wsl -d Ubuntu --cd ~ bash -l OpenRTX-DM32UV/tools/<script>`
  (con `--exec` la `~` no se expande).
