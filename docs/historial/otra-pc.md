# Seguir en otra PC

Cómo llevar el proyecto, el Ubuntu de WSL y el contexto de Claude a otra computadora y seguir donde quedó.

## Dónde quedamos (2026-12-12)

- Fase 1 cerrada: la v0.1.0 está en el radio y pasó lo principal de la lista de chequeo
  (`releases/v0.1.0/NOTAS.md`). Etiqueta `v0.1.0` y `main` al día en los tres repositorios.
- Fase 2 (FM): plan propuesto, **sin aprobar todavía**. Se empieza solo con el OK del usuario. Resumen:
  - **v0.2.0, solo recepción** (el PTT sigue sin hacer nada): driver del FD6818 a partir del de RadioFoundry
    (MIT, se conservan su encabezado y copyright), detección de la variante de la placa de RF (A clásica / B nueva;
    sin ninguna, se bloquea la transmisión), sintonía VHF/UHF, 12,5/25 kHz, audio al parlante, S-meter,
    silenciador, CTCSS/DCS en recepción, lectura de la calibración de fábrica (página `0xA7000` de la memoria de
    datos en este radio; solo lectura). Pruebas en el emulador (su modelo del FD6818 con `DM32_RF_ENV`).
  - **v0.2.1, transmisión en baja potencia**: micrófono → modulador del HR_C7000 (como en el HD2) → FD6818 → PA,
    potencia y centro de portadora de la calibración; PTT ignorado si llegaron bytes por el cable en los últimos
    50 ms; solo bandas de aficionado y potencia baja. OK aparte antes de flashearla.
  - **v0.2.2, canales**: leer el codeplug de Baofeng (solo lectura) para seguir usando el CPS de fábrica.
  - Rama `fase-2-fm` en `firmware/` y `miosix-kernel/`, saliendo de `main`.
- Fuentes de la fase 2: `referencias/RadioFoundry/.../docs/spec/hardware-dm32.md` (secciones 8, 9 y 11),
  `drivers/rf/fd6818/`, `boards/dm32/radio_dm32.c`, `docs/testing/dm32-bringup.md`; en `firmware/`,
  `platform/drivers/baseband/radio_HD2.cpp`.

## Qué se lleva

Todo sale de `E:\Boludeces de Vahnovan\para-llevar\`:

| Archivo | Qué es |
|---|---|
| `OpenRTX-DM32UV.zip` | El proyecto con sus tres repositorios git (historia, ramas, etiquetas), el respaldo del radio, las versiones y las referencias. Sin compilaciones |
| `ubuntu-wsl.tar.gz` | El Ubuntu de WSL ya armado: compilador `csky-miosix-elf`, emulador, clang-format |
| `claude\` | La memoria de Claude (`memory\`) y esta conversación (`*.jsonl`) |
| `LEEME.md` | Esta guía |
| `SHA256SUMS.txt` | Huellas de los dos archivos grandes, para comprobar la copia (`Get-FileHash`) |

Se copia con un pendrive o un disco externo. **El respaldo del radio (`respaldo-radio/*.bin`) es único**: no se borra
de esta PC hasta comprobar en la otra que sus huellas coinciden (el instalador lo hace con `-Revisar`).

## En la otra PC: lo que hace el usuario

1. Instalar la app de Claude y Python 3.12 de python.org (para flashear).
2. Elegir una carpeta local, fuera de OneDrive. Si la PC tiene disco `E:`, usar `E:\Boludeces de Vahnovan` y
   todo queda igual que acá.
3. Copiar ahí la carpeta `para-llevar` y descomprimir `OpenRTX-DM32UV.zip` en esa carpeta.
4. Abrir Claude (pestaña Code) en esa carpeta y escribir:
   *"Leé `OpenRTX-DM32UV/docs/otra-pc.md` y terminá de armar esta PC."*

## En la otra PC: lo que hace Claude

`<CARPETA>` es la carpeta elegida (por ejemplo `E:\Boludeces de Vahnovan`).

1. **WSL.** `wsl --status`. Si no está: `wsl --install --no-distribution` y reiniciar (en esta PC hubo que activar
   la virtualización: el error 0x80370114 al arrancar Ubuntu).
2. **Ubuntu.** Importarlo con el mismo nombre, con su disco dentro de la carpeta:
   ```
   wsl --import Ubuntu "<CARPETA>\wsl-ubuntu" "<CARPETA>\para-llevar\ubuntu-wsl.tar.gz"
   ```
   Trae `/etc/wsl.conf` con el usuario `gae` por defecto. Si la carpeta no es `E:\Boludeces de Vahnovan`, rehacer
   el enlace `/home/gae/OpenRTX-DM32UV` para que apunte a `/mnt/<letra>/<ruta>/OpenRTX-DM32UV` (con un script en
   el scratchpad, por las comillas).
3. **Comprobar el entorno** (deben pasar igual que acá):
   ```
   wsl -d Ubuntu --cd ~ bash -l OpenRTX-DM32UV/tools/compilar-dm32uv.sh
   wsl -d Ubuntu --cd ~ bash -l OpenRTX-DM32UV/tests/qemu/correr-todo.sh
   powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1 -Revisar
   ```
   Este último comprueba las huellas del respaldo del radio. Para flashear hace falta `py -m pip install pyserial`.
4. **Memoria de Claude.** Copiar `para-llevar\claude\memory\` a
   `%USERPROFILE%\.claude\projects\<NOMBRE>\memory\`, donde `<NOMBRE>` es la ruta de la carpeta donde se abre
   Claude con cada carácter que no sea letra o número cambiado por `-` (`E:\Boludeces de Vahnovan` →
   `E--Boludeces-de-Vahnovan`). Desde la sesión siguiente Claude la carga solo.
5. **La conversación** (opcional). Copiar `para-llevar\claude\*.jsonl` (y su carpeta del mismo nombre) a
   `%USERPROFILE%\.claude\projects\<NOMBRE>\`. Con Claude Code en una terminal, `claude --resume` en `<CARPETA>`
   la debería listar para seguirla tal cual. Si no aparece, no importa: la memoria y este documento alcanzan.
6. Avisar al usuario que todo pasó y presentarle el plan de la fase 2 de arriba para que lo apruebe.

Reglas que siguen valiendo: [flujo de trabajo](flujo-de-trabajo.md), `firmware/AGENTS.md`, y las de seguridad del
radio (no tocar el bootloader debajo de `0xC000`, no escribir la memoria de datos fuera de `0xFE0000`–`0xFEFFFF`,
nada se flashea ni transmite sin el OK del usuario).
