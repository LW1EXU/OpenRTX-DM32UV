# v0.4.5-alpha.1: Codificador de voz D-Star nuevo (de prueba)

> **Versión de prueba.** Este binario todavía no se instaló en ningún radio. La recomendada sigue siendo la
> [v0.4.4](https://github.com/LW1EXU/OpenRTX-DM32UV/releases/tag/v0.4.4).

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.4.5-alpha.1.bin`, 369 792 bytes (91 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `87eaa6b3f210dc94ade551c314a52faf385b4f06fea18fd67fc7ba6bb4300a22` |
| Base | v0.4.4 |
| Versión que muestra el radio | `5f1dd3b` |

## Qué cambia respecto de v0.4.4

- **Codificador de voz D-Star nuevo.** Al transmitir con la v0.4.4, la voz se escuchaba tapada en otros equipos. El
  codificador nuevo calcula el tono, las partes sonoras y el volumen de cada banda sobre el mismo tramo de audio.
- **Más agudos antes de codificar.** El balance queda parecido al de la misma voz codificada por un Icom IC-705.
- **Las pausas ya no cortan palabras** y el micrófono arranca sin golpe.
- **Banco de pruebas del audio D-Star en la PC** (`tests/dstar/`) y comandos `MIC` para grabar el micrófono del radio por
  el cable.

La recepción de D-Star, FM, M17, APRS y satélites no cambian.

## Qué se probó

- **Calidad en la PC:** puntaje PESQ de 2,98 con 10 voces. La v0.4.4 da 2,16 y OpenDMR, 2,97.
- **Pruebas unitarias:** 14 de 14.
- **Emulador:** arranque, teclas, modos y ajustes pasan. Ajustes se corrió con los tiempos duplicados, porque la PC
  usada emula lento.
- **En el radio, con una compilación anterior del codificador y sin el realce de agudos:** 8 ms como máximo por cuadro de
  20 ms. En un IC-705 la voz mejoró, pero siguió sonando tapada y robótica. Por eso se agregó el realce.

**Falta:** instalar este binario y escuchar por aire si el realce lo resuelve.
