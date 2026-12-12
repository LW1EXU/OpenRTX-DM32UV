#!/bin/bash
# Paquetes de Ubuntu que necesita el proyecto. Se corre una vez, como root:
#   wsl -d Ubuntu -u root --exec bash ~/OpenRTX-DM32UV/tools/instalar-dependencias.sh
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive

paquetes=(
    # Generales y OpenRTX (emulador en la PC: SDL2, codec2)
    git build-essential meson ninja-build pkg-config python3 python3-pip python3-venv
    libsdl2-dev libcodec2-dev cmake rsync curl wget xz-utils file unzip patch
    # radio_tool, que meson exige al configurar (tools/radio-tool.sh)
    libusb-1.0-0-dev libreadline-dev
    # Compilador csky-miosix-elf (receta de miosix: tools/compiler/gcc-15.2.0-mp4.2-csky/readme.md)
    texinfo bison flex byacc lzip libncurses-dev libelf-dev libexpat1-dev perl
    libgmp-dev libmpfr-dev libmpc-dev libisl-dev
    # Emulador dm32uv-qemu
    libglib2.0-dev libpixman-1-dev libslirp-dev
)

apt-get update -qq
apt-get install -y -qq "${paquetes[@]}"
echo "Dependencias instaladas."
