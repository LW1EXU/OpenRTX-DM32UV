# Cómo se trabaja en este proyecto

## Qué se busca

Un firmware libre para el DM-32UV, para radioaficionados, con **FM, D-Star y M17** bien hechos, más APRS y satélites. Que se
use con la comodidad de un Icom, en español, y que cualquiera pueda instalarlo siguiendo la guía. No tiene fin comercial y
se publica todo el código.

Lo que pidió LW1EXU: ser profesionales y prolijos, revisar siempre el código para mejorarlo, un solo repositorio ordenado y
hablar los temas grandes antes de empezarlos.

## Principios

1. **El radio decide.** Una prueba de PC mejor no alcanza. En audio decide el oído, comparando por aire con otro equipo.
2. **Pocos cambios por vez**, para saber qué causó una mejora o una falla.
3. **Causa antes que parche.** Medir, explicar la falla y recién después corregir. No subir valores al azar.
4. **Se dice lo que no se sabe.** Lo deducido se anota como deducido.
5. **Nada que anda se rompe por algo nuevo.** Cada versión se puede volver atrás.
6. **Código propio y licencias claras** (`GPL-3.0-or-later`). Se respetan los avisos de terceros.
7. **Documentar al terminar cada paso**, no al final.

## Lo que ya aprendimos

**Voz de D-Star al transmitir.** Sonaba "tapada, abajo del agua".
- El micrófono y los tiempos estaban bien. El problema era el codificador, y se reescribió en la v0.4.5.
- El banco de pruebas daba bueno y por aire seguía mal: codificador y banco usaban las mismas reglas equivocadas (las de
  mbelib), así que coincidían entre sí. **Una prueba que comparte los supuestos del código no lo prueba.**
- Al comparar con un IC-705 se vio que faltaban agudos, y las mediciones del chip DVSI publicadas por VA3BPF dieron las
  reglas correctas. Con eso la v0.4.6 quedó bien.
- No volver a las tablas de mbelib para tono, cantidad de armónicos ni ganancia.

**Errores de D-Star al transmitir.** Faltaba el bit de paridad 69 del Golay. Un receptor tolerante lo escondía; el medidor
del hotspot no. Al corregirlo, los errores bajaron de 1,7–2,1 % a 0,5–0,6 % en el radio.

**Letras cambiadas en el mensaje.** No es la frecuencia: moverla 300 Hz a cada lado empeora. Tampoco es exceso de nivel: bajarlo
empeora. Queda sin resolver.

**APRS.** El FD6818 en modo FM no entrega la señal al decodificador. Por eso en APRS se recibe por la vía digital.

**Satélites.** El cálculo se comparó con una referencia (Vallado). Los datos orbitales vencen: hay que actualizarlos con
`tools/satelites-keps.py` antes de sospechar del cálculo.

**Trabajo con IA.** Una versión quedó sin subir y el código llegó a estar repartido en tres repositorios. Por eso ahora hay
uno solo y se sube al terminar cada paso.

## Caminos descartados

| Camino | Por qué no |
|---|---|
| DMR | Fuera del objetivo del proyecto |
| Copiar código de OpenDMR | Su licencia no permite uso comercial y no es compatible con GPL. LW1EXU eligió código propio apoyado en sus mediciones. Usarlo de base quedó solo como último recurso, y lo decide LW1EXU |
| FreeRTOS o firmware desde cero | Ver [decisiones](desarrollo/decisiones/). Se usa OpenRTX con Miosix |
| D-Star anterior a la v0.4.0 | Reemplazado por completo. Queda en `archivo/dstar-viejo-v0.3.2dev`, solo como archivo |
| Versiones de uso diario con monitores de diagnóstico | Pueden bloquear el sistema. Van en ramas de prueba |
