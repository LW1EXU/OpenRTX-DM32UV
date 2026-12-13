# Plan v6 — De "funciona a veces" a sólido y estable

**Estado:** APROBADO por el usuario (2026-12-13), con el agregado de la Fase 0A.

## Objetivo

Firmware estable y predecible en el uso diario antes que funciones nuevas:
cada tecla hace siempre lo que debe (sin trabas ni movimientos acumulados), el
equipo nunca queda colgado "recibiendo", D-Star y APRS funcionan de forma
repetible, y M17/FM siguen como están (excelentes).

## Problemas reportados (punto de partida)

1. Al recorrer menús hay botones que no responden; el cursor se traba y después
   "se pone al día" moviendo las posiciones pendientes.
2. Al recibir D-Star el equipo se traba y queda "recibiendo" sin señal.
3. Recepción D-Star mala (cortes / robótico / tapado).
4. APRS TX: en DDS funciona cuando quiere; en FM-RAM sale pero el otro equipo
   no decodifica.
5. APRS RX: decodifica solo con señal fuerte.
6. En general el equipo es difícil de usar con este firmware.

Nota: la prueba de campo previa al plan pudo haber corrido sobre una imagen
mezclada (un flasheo informó fallo pero había escrito 74 de 76 sectores). A
partir de ahora el estado del flash se verifica siempre.

## Fases

**Fase 0A — Revisión completa del código (pedido del usuario).** Leer todo el
código que se compila para el DM-32UV (drivers, target, rtx, UI, core,
protocolos, integración con Miosix) buscando errores, problemas de
concurrencia, contradicciones y todo lo que se pueda mejorar para estabilizar.
Entregable: `docs/REVISION_V6.md` con cada hallazgo (archivo:línea, gravedad,
evidencia, arreglo propuesto) y los arreglos aplicados uno por uno.

**Fase 0 — Base confiable.** Flasheo siempre verificado por relectura completa
(y entender el falso fallo); registro de diagnóstico por cable (latencia de
teclas, carga por hilo, estados); reproducir cada síntoma en emulador o equipo
con procedimiento escrito.

**Fase 1 — Investigación de otros firmwares** (clonar y estudiar; sin copiar
código de licencia incompatible): OpenRTX upstream, OpenGD77, Dire Wolf,
MMDVM/MMDVMHost, mbelib-neo; VA3BPF/OpenDMR solo para registros de hardware.
Entregable: informe corto de cómo lo resuelve cada uno y qué adoptamos.

**Fase 2 — UI y teclado (prioridad 1).** Por qué se pierden o acumulan teclas;
arreglo mostrado en el emulador para aprobación del usuario.

**Fase 3 — D-Star RX/TX.** Eliminar el "trabado recibiendo"; calidad de audio
medida con capturas reales.

**Fase 4 — APRS RX/TX.** TX que el otro equipo decodifique siempre (medir la
desviación real; comparar con Dire Wolf); RX más sensible.

**Fase 5 — Regresión y campo.** Lista de verificación fija para cada versión,
en emulador y en el equipo.

## Reglas de trabajo

- Un problema por vez, en orden.
- Cada cambio pasa los 3 niveles de verificación.
- Nunca flashear sin confirmación explícita del usuario.
- Mostrar en el emulador y preguntar antes de la prueba en el equipo.
- Todo registrado en `docs/BITACORA.md`.
- Sin funciones nuevas hasta terminar las fases 2 a 4.
