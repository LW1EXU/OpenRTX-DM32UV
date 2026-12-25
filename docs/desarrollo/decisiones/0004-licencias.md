# 0004. Licencias y D-Star aislado

Fecha: 2026-12-12. Estado: aceptada, reemplazada en parte.

> **Actualización.** Desde la v0.2.0-alpha.1 el firmware no usa el traductor AMBE de OpenDMR. Desde la
> v0.4.0 usa una implementación propia en punto fijo, GPL-3.0, con tablas ISC de mbelib, en
> `firmware/openrtx/src/protocols/DSTAR/`, y el proyecto se
> publica con D-Star incluido. Lo que sigue es la decisión original.

## Contexto

| Pieza | Licencia | Se puede mezclar con GPLv3 |
|---|---|---|
| OpenRTX | GPLv3 | Es la base |
| RadioFoundry | MIT | Sí |
| FreeRTOS | MIT | Sí |
| Codec2 | LGPL 2.1 | Sí |
| OpenDMR | BSD con cláusula 4: prohíbe el uso comercial | No: la GPL no admite restricciones extra |
| Traductor AMBE de OpenDMR (`vocoder/`) | Igual que OpenDMR; partes ISC (de mbelib). AMBE está patentado por DVSI | No |
| dm32uv-qemu | PolyForm Noncommercial 1.0.0 | Es una herramienta, no va dentro del firmware |

El único traductor de voz AMBE que funciona en este chip es el de OpenDMR. D-Star sin AMBE no tiene voz.

## Decisión

- Todo lo nuevo dentro de `firmware/` es GPLv3. Los drivers se toman de RadioFoundry (MIT).
- OpenDMR se usa solo como documentación del hardware, sin copiar su código, salvo una excepción: el traductor AMBE.
- El traductor AMBE y lo que dependa de él va en `firmware/dstar/`, con su licencia original y separado del resto.
- **El firmware con D-Star es de uso personal y no se publica.** Una versión sin `firmware/dstar/` sí se podría
  publicar bajo GPLv3.

## Consecuencias

- Para publicar con D-Star haría falta el permiso escrito del autor de OpenDMR (Junqiang Shi, VA3BPF) y resolver la
  patente de AMBE.
- La compilación tiene una opción para incluir o dejar afuera D-Star.
