# Cómo continuar el desarrollo en otra PC

Guía rápida para retomar exactamente desde `v0.2.0-alpha.1` en otra máquina Linux (o Windows + WSL2).

## 1. Clonar el proyecto completo

```bash
git clone --recursive https://github.com/LW1EXU/OpenRTX-DM32UV.git
cd OpenRTX-DM32UV
```

> El repositorio incluye `firmware/` (rama `all-in-fm-m17-dstar`) y `miosix-kernel/` (rama `main`) como submódulos.
> El respaldo de fábrica (`respaldo-radio/*.bin`) **no** se sube a GitHub por seguridad; copialo localmente si querés usar `--original` o la prueba `ajustes.sh` con tu imagen de datos real.

## 2. Entorno de compilación

En Linux (Ubuntu/Debian/Gentoo) o WSL2:
- **Nivel 1 (PC):** `gcc`, `g++`, `meson`, `ninja`, `libsdl2-dev`, `libreadline-dev`.
- **Nivel 2 (DM-32UV):** toolchain `csky-miosix-elf` 15.2.0 (se puede armar con `tools/armar-compilador.sh` o copiar la carpeta `herramientas/toolchains/csky-miosix-elf-se` junto al proyecto).
- **Nivel 3 (QEMU):** `dm32uv-qemu` (`qemu-system-cskyv2`, se arma con `tools/armar-qemu.sh` o copiando `herramientas/herramientas/qemu`).
- **Flasheo:** Python 3 + `pyserial` (`tools/instalar-dm32uv.sh` / `tools/instalar-dm32uv.ps1`).

## 3. Comandos principales

```bash
# Nivel 1: compilar emulador PC y correr 12 tests unitarios
bash tools/emulador.sh pruebas

# Nivel 2: compilar firmware DM-32UV (genera build_dm32uv/openrtx_dm32uv.bin)
bash tools/compilar-dm32uv.sh

# Nivel 3: correr toda la suite QEMU (arranque, teclas, ajustes, modos)
bash tests/qemu/correr-todo.sh

# Verificar binario antes de flashear (no toca el radio)
bash tools/instalar-dm32uv.sh --revisar

# Flashear por /dev/ttyUSB0 (radio apagado, prender sin apretar teclas cuando lo pida)
bash tools/instalar-dm32uv.sh
```

## 4. Reglas de seguridad innegociables

1. **Nunca** escribir ni borrar memoria de programa por debajo de `0xC000` (bootloader de Baofeng).
2. **Nunca** escribir ni borrar memoria de datos fuera de `0xFE0000–0xFEFFFF` (`nvmem_DM32UV.c` lo impide en `guard_write`/`guard_erase`; la calibración en `0xA7000` es estrictamente solo lectura).
3. **Nunca** subir `respaldo-radio/*.bin` a un repositorio público ni borrar las copias de respaldo.

## 5. Estado actual (`v0.2.0-alpha.1`)

- Compilado, verificado en los 3 niveles (12/12 unit tests Linux, 4/4 QEMU, DSP fixed-point OK) y flasheado en el DM-32UV (`52/52` sectores).
- Pendiente inmediato: relevar y corregir los detalles detectados en las primeras pruebas reales sobre el handy (FM, M17, D-Star, niveles de audio/desviación, UI).
