# Cómo continuar el desarrollo en otra PC

Guía rápida para retomar exactamente desde `v0.3.0` (monorepo unificado) en otra máquina Linux (o Windows + WSL2).

## 1. Clonar el proyecto completo (un solo repositorio)

```bash
git clone https://github.com/LW1EXU/OpenRTX-DM32UV.git
cd OpenRTX-DM32UV
```

> Todo vive en un único repositorio (`firmware/`, `miosix-kernel/`, `tools/`, `tests/`, `docs/` y `releases/`), sin submódulos.
> El respaldo de fábrica (`respaldo-radio/*.bin`) **no** se sube a GitHub por seguridad; copialo localmente si querés usar `--original` o la prueba `ajustes.sh` con tu imagen de datos real.

## 2. Entorno de compilación

En Linux (Ubuntu/Debian/Gentoo) o WSL2:
- **Nivel 1 (PC):** `gcc`, `g++`, `meson`, `ninja`, `libsdl2-dev`, `libreadline-dev`.
- **Nivel 2 (DM-32UV):** toolchain `csky-miosix-elf` 15.2.0 (se puede armar con `tools/armar-compilador.sh` o copiar la carpeta `herramientas/toolchains/csky-miosix-elf-se` junto al proyecto).
- **Nivel 3 (QEMU):** `dm32uv-qemu` (`qemu-system-cskyv2`, se arma con `tools/armar-qemu.sh` o copiando `herramientas/herramientas/qemu`).
- **Flasheo:** Python 3 + `pyserial` (`tools/instalar-dm32uv.sh` / `tools/instalar-dm32uv.ps1`).

## 3. Comandos principales

```bash
# Nivel 1: compilar emulador PC y correr 13 tests unitarios Catch2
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

## 4. Continuidad para desarrolladores e IA

Antes de tocar código, leer obligatoriamente:
1. [`AGENTS.md`](../AGENTS.md)
2. [`docs/ESTADO_ACTUAL.md`](ESTADO_ACTUAL.md)
3. [`docs/BITACORA.md`](BITACORA.md)

Y registrar cada hito completado usando `bash tools/registrar-paso.sh`.

## 5. Reglas de seguridad innegociables

1. **Nunca** escribir ni borrar memoria de programa por debajo de `0xC000` (bootloader de Baofeng).
2. **Nunca** escribir ni borrar memoria de datos fuera de `0xFE0000–0xFEFFFF` (`nvmem_DM32UV.c` lo impide en `guard_write`/`guard_erase`; la calibración en `0xA7000` es estrictamente solo lectura).
3. **Nunca** subir `respaldo-radio/*.bin` a un repositorio público ni borrar las copias de respaldo.
