# Plan de versiones: v0.4.7 a v0.7.0

Gae aprobó empezar la v0.5.0 por los menús y le gustó la maqueta. **El contenido de la v0.6.0 y la v0.7.0 es una propuesta
nuestra**: antes de empezar cada una hay que conversarla con Gae. El orden también puede cambiar si lo pide.

## Reglas para todas las versiones

- Un tema por rama y por pull request. No empezar un tema nuevo con el anterior a medio probar en el radio.
- **Terminado** significa: 3 niveles de prueba pasados, manual y checklist actualizados, probado por Gae en el radio y subido.
- Presupuesto medido en el PR 11: 384 728 bytes de programa (sobra más de la mitad) y unos 71 KB de RAM libre al arrancar.
  **El límite es la RAM.** Todo búfer grande se justifica con números, y nada grande va en el stack.
- Los datos del usuario se pueden leer después de actualizar. Si cambia un formato, se migra y se prueba también la vuelta a
  la versión anterior.
- Reutilizar lo que OpenRTX ya tiene antes de escribir algo nuevo.
- Revisar el código seguido, como pidió Gae. La revisión automática de los lunes está pausada. Falta revisar: códec de M17, micrófono y partes de `ui_main.c` y
  `ui_menu.c`.

## v0.4.7: cerrar lo que está en prueba

Base: `prueba-conjunta`. No se agregan funciones. Falta probar en el radio:

- [x] Nivel de modulación de D-Star medido: queda como está ([detalle](CONTINUAR.md#próximo-paso-concreto)).
- [ ] D-Star al recibir: la voz se entiende igual o mejor que en la v0.4.6, también con señal débil y con PTT cortos.
- [ ] RPT1/RPT2 cargados desde el teclado; se entra a un reflector y se escucha la vuelta.
- [ ] Smart Beacon manejando: más seguido al ir rápido o doblar, y espaciado si está quieto. Con el GPS apagado no manda una
      posición vieja.
- [ ] Avisos de TOT y de canal ocupado.
- [ ] FM, M17, doble escucha y un pase de satélite sin nada que ande peor.

Terminada: Gae confirma la lista, se prueba el binario final y pide publicarla.

## v0.5.0: comodidad de todos los días

**En pausa por pedido de Gae.** Orden aprobado: menús, canales, escáner y escuchados. El detalle técnico está en el
[plan de la v0.5.0](desarrollo/plan-v0.5.0.md).

### 1. Menús y pantallas (hecho en el PR 11, falta el radio)
Unir con la v0.4.7 y probar la sección "Satélites y batería (v0.5.0)" de `tests/hardware/checklist.md` en esa rama. Mirar
también acentos, menú rápido y que se entienda todo sin manual.

### 2. Canales y zonas
- **Qué:** guardar lo que hay en el VFO como canal, con nombre, modo, tono, desplazamiento y RPT1/RPT2 en D-Star. Agrupar en
  zonas. Editar, borrar y cargar desde una planilla en la PC.
- **Dónde:** `CONFIG_NO_CODEPLUG` esconde hoy bancos, canales y contactos. Las funciones `cps_*` del DM-32UV son un
  reemplazo vacío (`platform/drivers/stubs/cps_io_stub.c`): hay que escribir el controlador real.
- **Guardado:** dentro de `0xFE8000–0xFEFFFF`. Los satélites usan unos 3,4 KB del principio y quedan unos 28 KB.
  `channel_t` ocupa 59 bytes y no guarda los campos de D-Star, así que entran **unos cientos** de canales (estimado).
  Reservar sectores propios sin pisar los de satélites, con versión, CRC y dos copias alternadas para que un corte de
  energía no borre todo.
- **Pruebas:** guardar y leer, zona llena, datos dañados, corte a mitad de escritura (en la PC) y que los satélites queden
  intactos.
- **Terminado:** Gae carga sus repetidoras desde la PC, cambia de canal con la perilla y siguen ahí al apagar y prender.

### 3. Escáner
- **Qué:** recorrer canales de una zona o un rango del VFO, parar con señal, seguir a los pocos segundos, saltear canales.
  Después, buscar el subtono de una repetidora.
- **Dónde:** el FD6818 entrega RSSI (`0x67`), ruido (`0x65`) y estado del subtono (`0x0C`), y `radio_dm32uv_retuneFast()`
  cambia de frecuencia. La tecla `6` del menú rápido está reservada. Depende de los canales.
- **Terminado:** encuentra una repetidora conocida, no se cuelga, PTT lo detiene y la perilla sigue apagando el equipo.

### 4. Teclas rápidas configurables
Elegir la función de algunas teclas. La tecla `#` del menú rápido está reservada para editarlas. Pocos bytes de ajustes:
guardar un índice por tecla.

### 5. Últimos escuchados
- **Qué:** lista de D-Star y M17 con indicativo, hora y mensaje. Una tecla para responderle a esa estación.
- **Dónde:** en RAM, unas 20 entradas. La cargan los modos digitales y la muestra la interfaz, con mutex.
- **Cuidado:** responder cambia el URCALL. Se tiene que ver en pantalla y volver a `CQCQCQ` fácilmente.

## v0.6.0: cosas piolas (propuesta)

| Orden | Función | Punto de partida y cuidado |
|---|---|---|
| 1 | Analizador de espectro con cascada | RSSI del FD6818 a ~1 ms por paso (dato del plan v4, sin medir). No se escucha mientras barre. Dibujar por líneas |
| 2 | Repetidoras cercanas por GPS, como el DR de Icom | Usa los canales de la v0.5.0 más latitud y longitud. Definir de dónde sale la lista y su licencia |
| 3 | Mensajes APRS con respuesta; posiciones comprimidas y Mic-E | Hoy solo entiende posiciones sin comprimir. Primero pruebas con tramas reales. Confirmar antes en el radio que APRS recibe |
| 4 | Radio FM comercial | Chip RDA5807M en `PTA25`/`PTA26`, sin controlador. Solo recepción; se calla si entra tráfico en el VFO |
| 5 | Temas de color y pantalla de recepción grande | Sobre la interfaz de la v0.5.0 |

## v0.7.0: lo ambicioso (propuesta)

| Función | Qué hay que resolver primero |
|---|---|
| Mensajes de texto en M17 | OpenRTX los agregó en su [v0.4.4](https://m17project.org/2026/05/01/openrtx-v0-4-4-release/). Traerlos de ahí, conservando autoría |
| Imágenes SSTV de la ISS | No entra una imagen completa en RAM: decodificar y dibujar por línea. Guardarla necesita más memoria |
| Grabar y repetir comunicados | En digital se guarda la voz ya codificada, que ocupa poco. Definir dónde |
| Handy como hotspot con la PC | Medir antes los tiempos por el cable, que hoy bloquea PTT y parlante |

**Decisión de Gae antes de la v0.7.0:** guardar imágenes o audio obliga a agrandar la zona donde el firmware puede escribir.
Ahí cerca hay datos de fábrica. Primero un estudio de qué hay en esa memoria, de solo lectura, y nada más hasta tener su
respuesta.

## Ideas sin versión

Banco de pruebas de M17, manos libres por voz (VOX), accesos a los canales meteorológicos.

## Fuera del proyecto

DMR, cifrado, ampliar la transmisión fuera de las bandas de radioaficionado y código copiado de OpenDMR.
