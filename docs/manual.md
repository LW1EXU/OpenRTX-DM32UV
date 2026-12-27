# Manual de uso

## Primera configuración

1. Prendé el radio y apretá la **tecla verde** para abrir el menú.
2. En `Settings → M17 → Callsign` y `Settings → D-STAR → Callsign`, cargá tu indicativo. De fábrica dice `N0CALL`.
3. Si usás APRS, activalo en `Settings → APRS → APRS En`, y revisá ahí mismo la frecuencia de tu zona (`Frequency`) y el
   `SSID`.
4. Para usar la posición, activá `Settings → GPS → GPS Enabled`.

Apagá siempre con la perilla: los ajustes se guardan en ese momento.

## Teclas en la pantalla principal

| Tecla | Qué hace |
|---|---|
| Números | Escribir la frecuencia |
| Perilla, arriba y abajo | Subir o bajar un paso |
| Verde | Abrir el menú, o confirmar |
| Roja | Volver |
| `*` | En FM, abrir el silenciador (monitor) |
| `#` | En FM, tono de 1750 Hz. En M17 y D-Star, menú de reflectores |
| `#` mantenida | En M17, escribir el indicativo de destino |
| SK2 | Cambiar entre VFO A y VFO B |
| SK1 | Menú de macros |

## Menú de macros

Mantené **SK1** alrededor de un segundo: el menú queda fijo. Apretá **SK1** de nuevo para salir.

| Tecla | En FM | En M17 y D-Star |
|---|---|---|
| `1` | CTCSS | Conectar reflector |
| `2` | Tono anterior | Desconectar reflector |
| `3` | Tono siguiente | Pedir información |
| `4` | Ancho de banda | Doble escucha |
| `5` | Cambiar de modo: FM, M17, D-Star | Igual |
| `6` | Potencia, de 50 mW a 10 W | Igual |
| `7` y `8` | Brillo | Igual |
| `9` | Bloquear el teclado | Igual |
| `0` | Doble escucha | Igual |
| `*` | Mandar una baliza APRS | Igual |
| Izquierda y derecha | Silenciador | Igual |

## Modos

**M17.** Apretá `#`, elegí el reflector y confirmá con la tecla verde en `Apply`.

**D-Star.** Cargá `RPT1` y `RPT2` en `Settings → D-STAR` si salís por una repetidora o un hotspot:
escribí la licencia, apretá `#` y poné la letra del módulo (`LW1EXU`, `#`, `B`). Si dejás vacío `RPT2`, dice `Auto` y sale
tu `Callsign` con `G`. En la pantalla principal, los reflectores se manejan con `#`, igual que en M17.

`Settings → D-STAR → Stby Beep` elige el pitido que suena cuando termina una señal recibida, como en los Icom. No depende
de `Key Beep`. Con un hotspot o una repetidora que contesta con tu indicativo, el pitido agudo después de soltar el PTT
confirma que tu señal llegó. En directo nadie contesta y no suena nada. No distingue un hotspot de una repetidora, ni
confirma que la señal haya llegado al reflector.

| Valor | Señal dirigida a tu indicativo | Cualquier otra señal |
|---|---|---|
| `Alarm` (de fábrica) | Alarma. Pitido agudo si empezó a menos de 5 segundos de la última señal o transmisión | Pitido normal |
| `High` | Pitido agudo | Pitido normal |
| `On` | Pitido normal | Pitido normal |
| `Off` | Nada | Nada |

**APRS.** Funciona sobre FM. Las estaciones recibidas están en `Menu → APRS`. Las balizas salen a mano (`*` en el menú de
macros), por tiempo (`Interval`) o según el movimiento (`SmartBcn`).

Con `SmartBcn` activado y posición de GPS, `Interval` no se usa. El radio manda una baliza:

- **En movimiento:** cada 45 s a 80 km/h o más, cada 90 s a 40 km/h y cada 3 min a 20 km/h o menos.
- **Al doblar:** a los 3 s, si pasaron 15 s desde la anterior. A pie hace falta un giro de más de 75°; a 40 km/h, de 19°.
- **Al arrancar o acelerar:** si ya pasó el tiempo que corresponde a la velocidad nueva.
- **Al detenerse:** una sola, después de un minuto quieto. Un semáforo corto no la dispara.
- **Quieto:** cada 15 min.

Si `SmartBcn` dice `No GPS`, falta activar el GPS o todavía no tiene posición. Mientras tanto se usa `Interval`.

**Satélites.** Ver la [sección siguiente](#satélites).

**Banda aérea.** Sintonizá entre 108 y 136 MHz: pasa a AM sola. Se puede cambiar en `Settings → Radio → AM Airband`. Es
solo recepción.

## Satélites

`Menu → Satellites` muestra los satélites ordenados por próximo pase. Los que están pasando ahora dicen `LIVE`.

**Antes de usarlo**, el radio necesita la hora, tu ubicación y datos orbitales recientes:

- Con el GPS activado, la hora y la ubicación se toman solas.
- Sin GPS, cargá tu localizador en `Sat Settings`, al final de la lista, y la hora por cable.
- Los datos orbitales envejecen: actualizalos cada una o dos semanas con el radio prendido y el cable puesto. La PC
  necesita internet.

```bash
python3 tools/satelites-keps.py /dev/ttyUSB0 --sync-hora --celestrak
```

Si aparece `NO RTC!`, falta la hora.

| Tecla | En la lista | Siguiendo un satélite |
|---|---|---|
| Verde | Abrir el satélite | En la ISS por APRS, mandar una baliza |
| `*` | Tomar la ubicación del GPS y recalcular | |
| Perilla | Moverse por la lista | Corregir la recepción a mano |
| `0` | | Volver a cero la corrección |
| `#` | | Cambiar la potencia |
| Roja | Volver |

La frecuencia se corrige sola por efecto Doppler y el subtono se pone solo.

## Límites

- Transmite solo en 144–148 MHz y 420–450 MHz.
- `Settings → Radio → TOT` corta las transmisiones largas. De fábrica está en 180 segundos.
- `BCL`, en el mismo menú, impide transmitir si el canal está ocupado.
