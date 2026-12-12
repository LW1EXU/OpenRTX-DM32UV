// SPDX-License-Identifier: GPL-3.0-or-later
//
// Prueba mínima de arranque en el DM-32UV: imprime por UART0 (el cable) una
// línea por segundo con el tiempo del sistema, y hace parpadear el LED verde.
// Si el reloj del sistema está bien configurado, las líneas salen cada 1 s
// exacto y los milisegundos avanzan de a 1000.

#include <cstdio>
#include <miosix.h>
#include <interfaces/bsp.h>

using namespace miosix;

int main()
{
    iprintf("arranque: miosix en marcha, placa %s\n", _MIOSIX_BOARDNAME);
    for(unsigned int n=1;;n++)
    {
        ledOn();
        Thread::sleep(100);
        ledOff();
        long long ms=getTime()/1000000LL;
        iprintf("arranque: segundo %u, tiempo %lld ms\n", n, ms);
        Thread::sleep(900);
    }
}
