#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Arma el emulador del DM-32UV: QEMU + csky-qemu (CPU C-SKY) + dm32uv-qemu (el radio).
# Usa las versiones fijadas en referencias/dm32uv-qemu (QEMU_COMMIT y CSKY_QEMU_COMMIT).
# Resultado: ~/herramientas/qemu/build/qemu-system-cskyv2
#
# Uso: bash tools/armar-qemu.sh
set -euo pipefail
export GIT_TERMINAL_PROMPT=0
# PATH limpio: las rutas de Windows con espacios rompen algunos scripts de compilación
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DESTINO="$HOME/herramientas"
DM32QEMU_COMMIT=6c1cbe1e497a2ce3fc5e1de5f9af5c4a17df4626  # docs/desarrollo/referencias.md
DM32QEMU="$(ls -d "$PROYECTO"/referencias/dm32uv-qemu/dm32uv-qemu-*/ 2>/dev/null | head -1 || true)"
if [[ -z "$DM32QEMU" ]]; then
    DM32QEMU="$PROYECTO/referencias/dm32uv-qemu/dm32uv-qemu-main"
    git init -q "$DM32QEMU"
    git -C "$DM32QEMU" fetch -q --depth 1 https://github.com/awkaplan/dm32uv-qemu.git "$DM32QEMU_COMMIT"
    git -C "$DM32QEMU" checkout -q --force FETCH_HEAD
fi
QEMU_COMMIT="$(cat "$DM32QEMU/QEMU_COMMIT")"
CSKY_COMMIT="$(cat "$DM32QEMU/CSKY_QEMU_COMMIT")"

mkdir -p "$DESTINO"
cd "$DESTINO"

# Baja un repositorio en un commit exacto, sin historia
bajar() {
    local url="$1" dir="$2" commit="$3"
    if [[ ! -d "$dir/.git" ]]; then
        git init -q "$dir"
        git -C "$dir" remote add origin "$url"
    fi
    if [[ "$(git -C "$dir" rev-parse HEAD 2>/dev/null || true)" != "$commit" ]]; then
        git -C "$dir" fetch -q --depth 1 origin "$commit"
        git -C "$dir" checkout -q --force FETCH_HEAD
        git -C "$dir" clean -qfdx
    fi
    echo "$dir en $(git -C "$dir" rev-parse --short HEAD)"
}

bajar https://github.com/qemu/qemu.git qemu "$QEMU_COMMIT"
bajar https://github.com/awkaplan/csky-qemu.git csky-qemu "$CSKY_COMMIT"

csky-qemu/install.sh qemu
bash "$DM32QEMU/install.sh" qemu

cd qemu
if [[ ! -f build/build.ninja ]]; then
    ./configure --target-list=cskyv2-softmmu --disable-docs --disable-werror
fi
ninja -C build qemu-system-cskyv2
./build/qemu-system-cskyv2 -M help | grep -i dm32
echo "Listo: $DESTINO/qemu/build/qemu-system-cskyv2"
