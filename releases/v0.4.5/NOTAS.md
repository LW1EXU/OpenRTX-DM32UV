# v0.4.5: Voz más clara al transmitir en D-Star

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.5.bin`, 369 792 bytes (91 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `87eaa6b3f210dc94ade551c314a52faf385b4f06fea18fd67fc7ba6bb4300a22` |
| Base | v0.4.4 |
| Versión que muestra el radio | `5f1dd3b` |
| Estado | Instalada en el radio de LW1EXU: arranca, y FM y D-Star andan |

Es el mismo binario que la v0.4.5-alpha.1, ya probado en el radio.

## Qué cambia respecto de v0.4.4

- **Codificador de voz D-Star nuevo.** Al transmitir con la v0.4.4, la voz se escuchaba tapada en otros equipos. El
  codificador nuevo calcula el tono, las partes sonoras y el volumen de cada banda sobre el mismo tramo de audio.
- **Más agudos antes de codificar.** El balance queda parecido al de la misma voz codificada por un Icom IC-705.
- **Las pausas ya no cortan palabras** y el micrófono arranca sin golpe.
- **Banco de pruebas del audio D-Star en la PC** (`tests/dstar/`) y comandos `MIC` para grabar el micrófono del radio por
  el cable.

La recepción de D-Star, FM, M17, APRS y satélites no cambian.

## Qué se probó

- **En el radio:** LW1EXU la usó en FM y en D-Star. D-Star le funcionó muy bien.
- **Calidad en la PC:** puntaje PESQ de 2,98 con 10 voces. La v0.4.4 da 2,16 y OpenDMR, 2,97.
- **Pruebas unitarias:** 14 de 14.
- **Emulador:** arranque, teclas, modos y ajustes pasan. Ajustes se corrió con los tiempos duplicados, porque la PC
  usada emula lento.
- **Tiempo:** 8 ms como máximo por cuadro de 20 ms, medido en el radio con una compilación anterior del codificador.

M17, APRS y satélites no se volvieron a probar en el radio con esta versión: su código es el de la v0.4.4.
