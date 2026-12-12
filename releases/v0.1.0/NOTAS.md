# v0.1.0: fase 1, arranque

Primera versión para el radio. OpenRTX con su interfaz original: pantalla, teclado, perilla, luz, batería, reloj y
ajustes guardados. **Sin RF**: no recibe ni transmite; el PTT no hace nada.

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.1.0.bin`, 126 504 bytes, se escribe desde `0xC000` |
| SHA-256 | `44f5f4c1d4a3e9b24ae70597f6ecce7e4d53aeaaf330e0e3bb1dab381cae7c20` |
| `firmware/` | `ed7beb3a` (rama `fase-1-arranque`, etiqueta `v0.1.0`) |
| `miosix-kernel/` | `593d4d4a` (rama `fase-1-arranque`, etiqueta `v0.1.0`) |
| Compilador | `csky-miosix-elf` 15.2.0 |
| Memoria | 126 KB de programa de 976 KB; heap libre al arrancar 120 760 de 125 816 bytes |

## Qué tiene

- Pantalla ST7789V 240x320; se mandan solo las filas que cambian.
- Teclado 5x4 con SK1 y SK2; perilla por interrupción, un paso por clic.
- Luz de fondo con brillo regulable (PWM) y luz del teclado.
- Batería (ADC), reloj interno, LED.
- Ajustes y VFO guardados en la memoria de datos, en `0xFE0000`–`0xFEFFFF`, al apagar con la perilla. El firmware no
  puede escribir fuera de esa ventana; la calibración y el codeplug de fábrica no se tocan.

## Pruebas en el emulador (nivel 3)

Todas pasan sobre este mismo binario (`pruebas-emulador.txt`):

- Arranque: miosix, reloj de 84 MHz, pantalla de inicio y principal, sin accesos raros.
- Teclas y perilla: menú, Canales, vuelta, la perilla cambia la frecuencia (`emulador-teclas.png`).
- Ajustes: la frecuencia cambiada sigue después de apagar y prender; solo se escribió el sector `0xFE0000`;
  apagar sin cambios no escribe nada (`emulador-ajustes.png`).

## Para mirar especialmente en el radio

- Colores: el logo de inicio tiene que salir naranja. Si sale celeste, el panel toma BGR (OpenDMR lo dice;
  RadioFoundry no).
- Sentido de la perilla y un paso por clic (en el emulador cada "clic" son dos).
- Que con la perilla de encendido el radio se apague del todo.

## Cómo instalar

```
powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1
```

Para volver al firmware de fábrica: el mismo comando con `-Original`. Para volver a OpenDMR:
`py tools\flashear.py COMn <opendmr.bin> --otro` (el COM del cable CH340).

## Flasheo

2026-12-12 12:55, por COM4: 31 sectores escritos desde `0xC000`, los 31 iguales al archivo al releerlos (10 s).
Arrancó en el radio.

## Lista de chequeo en el radio

2026-12-12, sección "Arranque" de `tests/hardware/checklist.md`. Sin fallas en lo revisado.

| Punto | Resultado | Nota |
|---|---|---|
| Arranca y muestra la pantalla de OpenRTX | OK | |
| Colores | OK | Logo naranja: el panel es RGB, MADCTL `0xC0` queda así |
| Perilla, sentido | OK | A la derecha sube la frecuencia |
| Perilla, un paso por clic | sin revisar | |
| Ajustes guardados | OK | La frecuencia cambiada sigue después de apagar y prender |
| Apagado con la perilla | OK | Se apaga del todo, no se reinicia |
| Imagen, teclas, luces, batería, reloj, Info, PTT | sin revisar | Se miran con el uso; nada raro informado |
| Vuelta al original (`-Original`) | sin revisar | El instalador lo controla con `-Revisar -Original` |
