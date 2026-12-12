#!/bin/bash
# Arma el compilador csky-miosix-elf (GCC 15.2.0 con C y C++, newlib, GDB) para el
# HR_C7000 del DM-32UV, con la receta del port de miosix (rama hd2-miosix-port).
#
#   wsl -d Ubuntu --exec bash ~/OpenRTX-DM32UV/tools/armar-compilador.sh
#
# Tarda alrededor de una hora y necesita unos 20 GB libres mientras compila.
# La receta no admite espacios en la ruta, por eso se compila en ~/build y no en
# /mnt/e/Boludeces de Vahnovan. El compilador queda en ~/toolchains, dentro de Ubuntu.
#
# Variante de CPU: ck803se, la de la receta. El HR_C7000 es el mismo chip en el HD2
# y en el DM-32UV, y su núcleo CK803S tiene la extensión DSP (ver
# miosix-kernel/miosix/arch/chip/hr_c7000/CMakeLists.txt).
set -euo pipefail

RECETA=~/OpenRTX-DM32UV/miosix-kernel/tools/compiler/gcc-15.2.0-mp4.2-csky
TRABAJO=~/build/gcc-15.2.0-mp4.2-csky
PREFIJO=~/toolchains/csky-miosix-elf-se

if [[ -d $PREFIJO ]]; then
    echo "Ya existe $PREFIJO. Borralo primero si querés armarlo de nuevo."
    exit 1
fi

# Arranca limpio, pero conserva las fuentes ya bajadas (downloaded/)
mkdir -p "$TRABAJO"
find "$TRABAJO" -mindepth 1 -maxdepth 1 ! -name downloaded -exec rm -rf {} +
rsync -a --exclude downloaded "$RECETA"/ "$TRABAJO"/
cd "$TRABAJO"

# GCC 15 de Ubuntu compila en C23 por defecto, y el configure de gmp 6.3.0 falla
# con C23 ("long long reliability test 1"). Las librerías de la PC se compilan en C17.
export CC="gcc -std=gnu17"

# WSL agrega al PATH las carpetas de Windows, con espacios ("Program Files"), y la
# receta pasa PATH=$PATH sin comillas a make. Se compila con el PATH de Linux solo.
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

# Instalación local, sin sudo
sed -i "s|^PREFIX=/opt/csky-miosix-elf-se|PREFIX=$PREFIJO|; s|^SUDO=sudo|SUDO=|" install-script.sh
grep -q "^PREFIX=$PREFIJO" install-script.sh
grep -q '^SUDO=$' install-script.sh

./download.sh
./install-script.sh -j"$(nproc)"
./cleanup.sh

linea="export PATH=$PREFIJO/bin:\$PATH"
grep -qxF "$linea" ~/.profile || echo "$linea" >> ~/.profile

"$PREFIJO"/bin/csky-miosix-elf-gcc --version | head -1
"$PREFIJO"/bin/csky-miosix-elf-g++ --version | head -1
echo "Compilador listo en $PREFIJO"
