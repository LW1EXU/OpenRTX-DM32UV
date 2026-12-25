# 0001. Partir de OpenRTX original

Fecha: 2026-12-12. Estado: aceptada.

## Contexto

Se quiere la interfaz de OpenRTX (la del MD-UV380) en el DM-32UV, con FM, M17 y D-Star. OpenDMR ya tiene todo eso en
este radio, pero su interfaz está pensada para DMR y no gusta. No existe un port público de OpenRTX al DM-32UV.

## Decisión

Usar OpenRTX original (`OpenRTX/OpenRTX`, rama `master`) como base y agregarle el DM-32UV como objetivo nuevo. La
interfaz no se rediseña. DMR no se incluye.

## Alternativas descartadas

- Seguir reorganizando OpenDMR: la estructura entera está pensada para DMR.
- Escribir un firmware desde cero: meses de trabajo extra sin ventaja sobre OpenRTX.

## Consecuencias

- El trabajo es de drivers y sistema, no de interfaz.
- Se pueden traer mejoras de OpenRTX original desde la rama `upstream`.
- Licencia GPLv3 para todo lo que se escriba dentro de `firmware/`.
