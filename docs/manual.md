# Manual de uso

## Primera configuración

1. Prendé el radio y apretá la **tecla de menú (☰)** para abrir el menú.
2. En `Ajustes → Modos → D-Star → Indicativo`, cargá tu indicativo. Es el mismo para M17 y APRS. De fábrica dice
   `N0CALL`.
3. Si usás APRS, activalo en `Ajustes → Modos → APRS → Activado`, y revisá ahí mismo la frecuencia de tu zona
   (`Frecuencia`) y el `SSID`.
4. Para usar la posición, activá `Ajustes → GPS y hora → GPS`. El huso horario está en la misma pantalla.

Apagá siempre con la perilla: los ajustes se guardan en ese momento.

## Teclas en la pantalla principal

| Tecla | Qué hace |
|---|---|
| Números | Escribir la frecuencia |
| Perilla, arriba y abajo | Subir o bajar un paso |
| Menú (☰) | Abrir el menú, o confirmar |
| Volver (la casita) | Volver |
| `*` | En FM, abrir el silenciador (monitor) |
| `#` | En FM, tono de 1750 Hz. En M17 y D-Star, menú de reflectores |
| `#` mantenida | En M17, escribir el indicativo de destino |
| SK2 | Cambiar entre VFO A y VFO B |
| SK1 | Menú rápido |
| SK2 mantenida | Doble escucha |

## Pantalla principal

- Arriba: modo, hora y batería. El candado avisa que el teclado está bloqueado y la mira, que el GPS está prendido (verde
  cuando tiene posición).
- Debajo de la frecuencia, en FM: el tono (`T` al transmitir, `R` al recibir, `TR` los dos) y el corrimiento. En D-Star y
  M17: el reflector enlazado o el destino.
- La tarjeta muestra la última estación escuchada en D-Star, M17 o APRS. Se borra al apagar.
- Al recibir aparece una franja verde con el tiempo, y al transmitir una roja. En D-Star y M17 se ve quién llama, su
  mensaje, a quién y por dónde.
- La marca blanca en la barra de señal es el silenciador: en FM se escuchan las señales que la pasan.

## Menú rápido

Mantené **SK1** alrededor de un segundo: el menú queda fijo. Apretá **SK1** de nuevo para salir.

| Tecla | En FM | En M17 y D-Star |
|---|---|---|
| `1` | Cambiar de modo: FM, M17, D-Star | Igual |
| `2` | Potencia, de 50 mW a 10 W | Igual |
| `3` | Usar el tono: no, los dos, al transmitir, al recibir | Soltar el reflector |
| `4` | Ancho de banda | Pedir información al reflector |
| `5` | Doble escucha | Igual |
| `7` | | Elegir un reflector |
| `8` | Mandar una baliza APRS | Igual |
| `9` | Bloquear el teclado | Igual |
| `*` | Brillo | Igual |
| `0` | Silenciador | Igual |

La perilla y las flechas ajustan lo que está recuadrado: el silenciador al abrir el menú, o lo último que tocaste entre
potencia, tono y brillo. `6` y `#` quedan reservadas para el escáner y para editar las teclas.

## Ajustes

| Grupo | Qué tiene |
|---|---|
| Radio | Corrimiento, sentido, paso, doble escucha, ahorro de batería, banda aérea |
| Transmisión | Potencia, tiempo máximo, canal ocupado |
| Audio | Micrófono, parlante, barra de volumen, tono de teclas, tono final |
| Pantalla | Brillo, reposo, ícono de batería |
| Modos | FM (tonos), D-Star, M17 y APRS |
| GPS y hora | GPS, hora por GPS, huso horario, fecha y hora |
| Teclas | Fijar el menú rápido con SK1 |
| Sistema | Restablecer, acerca de |

La tecla de menú entra o empieza a cambiar un valor, la perilla lo ajusta y la misma tecla lo deja. Las flechas izquierda y
derecha lo cambian directamente.

## Modos

**M17.** Apretá `#`, elegí el reflector y confirmá con la tecla de menú en `Aplicar`.

**D-Star.** Cargá `RPT1` y `RPT2` en `Ajustes → Modos → D-Star` si salís por una repetidora. Los reflectores se manejan con `#`,
igual que en M17.

**APRS.** Funciona sobre FM. Las estaciones recibidas están en `Menú → APRS`. Las balizas salen a mano (`8` en el menú
rápido), por tiempo (`Intervalo`) o según el movimiento (`SmartBeacon`).

**Satélites.** Ver la [sección siguiente](#satélites).

**Banda aérea.** Sintonizá entre 108 y 136 MHz: pasa a AM sola. Se puede cambiar en `Ajustes → Radio → Banda aérea`. Es
solo recepción.

## Satélites

`Menú → Satélites` muestra los satélites ordenados por próximo pase. Los que están pasando ahora dicen `YA`.

**Antes de usarlo**, el radio necesita la hora, tu ubicación y datos orbitales recientes:

- Con el GPS activado, la hora y la ubicación se toman solas. Es lo más preciso: 30 segundos de error en el reloj corren
  la posición de la ISS hasta 29°.
- Sin GPS, cargá tu localizador en `Ajustes`, al final de la lista, y la hora por cable.
- Los datos orbitales envejecen: actualizalos cada una o dos semanas con el radio prendido y el cable puesto. La PC
  necesita internet.

```bash
python3 tools/satelites-keps.py /dev/ttyUSB0 --sync-hora --celestrak
```

Si abajo aparece `Falta poner la hora`, cargala por cable o en `Ajustes → GPS y hora`.

| Tecla | En la lista | Siguiendo un satélite |
|---|---|---|
| Menú (☰) | Abrir el satélite | En la ISS por APRS, mandar una baliza |
| `*` | Tomar la ubicación del GPS y recalcular | En SO-50, preparar el tono de activación (74,4 Hz) para la próxima transmisión |
| Perilla | Moverse por la lista | Corregir la recepción a mano |
| `0` | | Volver a cero la corrección |
| `#` | | Cambiar la potencia |
| Volver (la casita) | Volver |

La frecuencia se corrige sola por efecto Doppler y el subtono se pone solo. La pantalla no se apaga durante el pase.

Al pie del seguimiento dice de hace cuántos días son los datos orbitales: verde hasta 7, naranja hasta 14 y rojo si son
más viejos.

**SO-50** se apaga solo a los 10 minutos. Para activarlo, apretá `*`, transmití 2 segundos y soltá: el tono normal vuelve
solo.

## Límites

- Transmite solo en 144–148 MHz y 420–450 MHz.
- `Ajustes → Transmisión → Tiempo máximo` corta las transmisiones largas. De fábrica está en 3 minutos.
- `Canal ocupado`, en el mismo menú, impide transmitir si el canal está ocupado.
