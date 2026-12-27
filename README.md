# OpenRTX para el Baofeng DM-32UV

Firmware libre para el handy **Baofeng DM-32UV**, basado en [OpenRTX](https://github.com/OpenRTX/OpenRTX). Reemplaza al
firmware de fábrica y agrega **M17** y **D-Star** a la FM de siempre, con APRS, GPS y seguimiento de satélites. No
incluye DMR.

![Pantallas de FM, M17, D-Star, doble escucha y menú de macros](docs/img/pantallas.png)

**[Descargar la última versión](https://github.com/LW1EXU/OpenRTX-DM32UV/releases)** ·
**[Cómo instalarlo](docs/instalar.md)** · **[Manual de uso](docs/manual.md)** · **[Cambios](CHANGELOG.md)**

> [!WARNING]
> Es un proyecto experimental de un radioaficionado, sin garantía. Hacé el respaldo de tu radio antes de instalar: tiene
> la calibración de fábrica de tu equipo, y no se recupera de otro lado. Para transmitir necesitás licencia de
> radioaficionado.

## Qué funciona

Versión recomendada: **v0.4.6**. Está en uso en el radio de LW1EXU.

- **FM:** 12,5 y 25 kHz, CTCSS, tono de 1750 Hz y DTMF.
- **M17:** transmisión y recepción, con reflectores.
- **D-Star:** transmisión y recepción de voz, con repetidoras y reflectores.
- **Satélites:** próximos pases, radar, corrección Doppler y baliza APRS por la ISS.
- **APRS** sobre FM: balizas manuales, por tiempo o según el movimiento, y lista de estaciones recibidas.
- **Banda aérea** en AM, de 108 a 136 MHz, solo recepción.
- **GPS** con localizador Maidenhead.
- **Doble escucha**, 9 niveles de potencia (50 mW a 10 W) y límite de tiempo de transmisión.

Todavía no están la radio FM comercial, el escáner ni la lectura de los canales cargados con el programa de Baofeng.

La transmisión está limitada a 144–148 MHz y 420–450 MHz.

## Instalarlo en tu handy

Necesitás el cable de programación USB del equipo (chip CH340), una PC con Linux o Windows y Python 3. La
[guía completa](docs/instalar.md) explica cada paso, los controladores y qué hacer si algo falla. En resumen, en Linux:

```bash
git clone https://github.com/LW1EXU/OpenRTX-DM32UV.git
cd OpenRTX-DM32UV
python3 -m pip install pyserial

# 1. Respaldo de tu radio (solo lee; unos 25 minutos)
python3 tools/respaldar.py /dev/ttyUSB0

# 2. Control previo, sin tocar el radio
bash tools/instalar-dm32uv.sh --revisar releases/v0.4.6/openrtx-dm32uv-v0.4.6.bin

# 3. Instalación (menos de un minuto)
bash tools/instalar-dm32uv.sh releases/v0.4.6/openrtx-dm32uv-v0.4.6.bin
```

En Windows, los pasos 1 y 3 son:

```powershell
py tools\respaldar.py COM6
powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1
```

Para volver al firmware de fábrica se usa el mismo instalador con `--original` (Linux) o `-Original` (Windows).

## Cómo funciona

El DM-32UV tiene un procesador HR_C7000, un transceptor FD6818 y un GPS ATGM336H. El proyecto junta tres piezas:

1. **OpenRTX** (`firmware/`): la interfaz, los modos de radio y los controladores de este equipo.
2. **Miosix** (`miosix-kernel/`): el sistema operativo de tiempo real sobre el que corre.
3. **El instalador** (`tools/`): escribe el firmware por el cable y después lo relee para compararlo.

El instalador escribe solo a partir de la dirección `0xC000`. El arranque de Baofeng, que está antes, no se toca, y por
eso se puede volver a instalar aunque una versión no arranque. El firmware guarda sus ajustes en una zona propia de la
memoria de datos y nunca escribe sobre la calibración de fábrica. Más detalle en el
[mapa de hardware](docs/desarrollo/hardware.md).

## Qué hay en cada carpeta

| Carpeta | Contenido |
|---|---|
| [`docs/`](docs/LEEME.md) | Guías de instalación y uso, y documentación técnica |
| [`releases/`](releases/LEEME.md) | Cada versión publicada: binario, huella y notas |
| `tools/` | Respaldo, instalación, compilación y publicación |
| `firmware/` | Código de OpenRTX con el DM-32UV agregado |
| `miosix-kernel/` | Código de Miosix con la placa del DM-32UV |
| `tests/` | Pruebas en el emulador y lista de chequeo para el equipo |
| `respaldo-radio/` | Donde queda el respaldo de tu radio (no se sube a GitHub) |

## Desarrollo

- [Compilar y probar](docs/desarrollo/compilar.md)
- [Publicar una versión](docs/desarrollo/publicar.md)
- [Estado actual y pendientes](docs/ESTADO_ACTUAL.md)
- [Reglas del proyecto](AGENTS.md), de lectura obligatoria antes de tocar código

## Créditos y licencias

Este fork es una creación de **Santiago Vahnovan (LW1EXU)**, que lo mantiene. Se apoya en el trabajo de [OpenRTX](https://github.com/OpenRTX/OpenRTX), el port al Ailunce HD2,
[Miosix](https://github.com/fedetft/miosix-kernel) (con el
[port al HR_C7000 de fenfir](https://github.com/fenfir/miosix-kernel)),
[RadioFoundry](https://github.com/awkaplan/RadioFoundry), Codec 2, mbelib, y
[OpenDMR](https://github.com/va3bpf/OpenDMR) de VA3BPF.

El firmware se distribuye bajo [GPL-3.0 o posterior](LICENSE), y cada archivo conserva el aviso de su autor. La
herramienta de `tools/externas/opendmr/`, que usa el instalador, es de OpenDMR, tiene
[su propia licencia](tools/externas/opendmr/LICENSE) y **prohíbe el uso comercial**.
