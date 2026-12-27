# v0.4.6: Voz de D-Star compatible con los radios Icom

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.6.bin`, 369 760 bytes (91 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `3e4b671fb22b273c4945e1c8f77645b8d5abd2c90f968c16b15a5016e7094adc` |
| Base | v0.4.5 |
| Versión que muestra el radio | `v0.4.5-1-gf9555bc` |
| Estado | Instalada y probada en el radio de LW1EXU |

## Qué cambia respecto de v0.4.5

- **La voz de D-Star sigue las reglas del chip de los radios comerciales**, al transmitir y al recibir. Hasta ahora usaba
  las de la biblioteca mbelib, que son distintas en el tono, la cantidad de armónicos, el volumen y la relación entre un
  cuadro y el siguiente. Por eso la voz se escuchaba mal en un Icom.
- El banco de audio (`tests/dstar/`) ahora compara contra un receptor que sigue esas reglas.

FM, M17, APRS y satélites no cambian.

Las reglas las midió Junqiang Shi, VA3BPF, autor de [OpenDMR](https://github.com/va3bpf/OpenDMR), en un IC-705. Se usan
sus números; el código es propio.

## Qué se probó

- **En el radio:** LW1EXU la instaló (91 sectores verificados) y D-Star le funcionó perfecto.
- **Calidad en la PC:** puntaje PESQ con 10 voces, suponiendo correctas las reglas medidas. Al transmitir, 3,00 (la
  v0.4.5 da 1,88 y OpenDMR, 2,97). Al recibir, 2,54 (1,69 y 2,94).
- **Pruebas unitarias:** 13 de 13.
- **Emulador:** arranque, teclas, ajustes y modos pasan, con los tiempos ampliados. Con los normales fallaron arranque,
  teclas y ajustes, porque la máquina usada emula lento.

FM, M17, APRS y satélites no se volvieron a probar en el radio con esta versión: su código es el de la v0.4.5.
