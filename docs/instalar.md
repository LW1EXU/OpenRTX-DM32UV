# Instalar el firmware en el DM-32UV

Todo se hace desde la PC con el cable de programación. Reservá unos 40 minutos la primera vez: casi todo es la espera
del respaldo.

## Antes de empezar

- El equipo tiene que ser un **Baofeng DM-32UV**. No sirve para otros modelos.
- Cable de programación USB del DM-32UV (chip CH340).
- Batería cargada.
- Una PC con Linux o Windows, y Python 3.

La instalación borra el firmware de fábrica, pero no el arranque de Baofeng ni la calibración. Los canales cargados con
el programa de Baofeng quedan guardados en el radio, aunque OpenRTX no los usa.

## 1. Preparar la PC

Descargá el proyecto con `git clone https://github.com/LW1EXU/OpenRTX-DM32UV.git`, o con **Code → Download ZIP** en
GitHub y descomprimilo. Los comandos que siguen se corren desde esa carpeta.

**Linux**

```bash
python3 -m pip install pyserial      # en Debian y Ubuntu: sudo apt install python3-serial
ls /dev/ttyUSB*                      # con el cable enchufado: el puerto, casi siempre /dev/ttyUSB0
```

Si después aparece "Permission denied", agregá tu usuario al grupo del puerto, cerrá la sesión y volvé a entrar:

```bash
sudo usermod -aG dialout "$USER"     # en Arch y Gentoo el grupo es uucp
```

**Windows**

1. Instalá Python desde [python.org](https://www.python.org/downloads/).
2. En una terminal: `py -m pip install pyserial`.
3. Enchufá el cable y buscá su número en el Administrador de dispositivos, en "Puertos (COM y LPT)": aparece como
   "USB-SERIAL CH340 (COM6)", por ejemplo. Si no aparece, falta el controlador CH340.

## 2. Hacer el respaldo de tu radio

Hacelo con el firmware de fábrica todavía puesto. **No uses el respaldo de otra persona**: la calibración es de cada
equipo.

```bash
python3 tools/respaldar.py /dev/ttyUSB0
```

En Windows: `py tools\respaldar.py COM6`.

Este paso solo lee. Son cuatro lecturas, dos de cada memoria para compararlas. En cada una:

1. Apagá el radio con el cable puesto y apretá Enter en la PC.
2. Cuando diga "PRENDÉ EL RADIO AHORA", prendelo sin tocar ninguna tecla.
3. Esperá a que termine. La pantalla negra y el LED apagado son normales.

Las dos lecturas largas tardan unos 11 minutos cada una. Si algo se corta, corré el mismo comando: sigue por la lectura
que falta. Al final quedan cuatro archivos `.bin` en `respaldo-radio/`. **Copiá esa carpeta a otro disco o a un
pendrive.**

## 3. Revisar sin tocar el radio

```bash
bash tools/instalar-dm32uv.sh --revisar releases/v0.4.4/openrtx-dm32uv-v0.4.4.bin
```

En Windows: `powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1 -Revisar`.

Tiene que terminar con "Controles bien".

## 4. Instalar

**Linux**

```bash
bash tools/instalar-dm32uv.sh releases/v0.4.4/openrtx-dm32uv-v0.4.4.bin
```

**Windows** (instala la última versión de `releases\` y busca el cable solo)

```powershell
powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1
```

1. Apagá el radio con el cable puesto y escribí `SI`.
2. Cuando lo pida, prendé el radio sin tocar ninguna tecla.
3. Esperá el mensaje "Listo: escrito y comparado". Tarda menos de un minuto.
4. Apagá el radio, desenchufá el cable y prendelo.

Tiene que aparecer el logo de OpenRTX en naranja. Seguí con la [primera configuración](manual.md#primera-configuración).

## Volver al firmware de fábrica

Usa el respaldo del paso 2:

```bash
bash tools/instalar-dm32uv.sh --original
```

En Windows: `powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1 -Original`.

## Si algo falla

| Qué pasa | Qué hacer |
|---|---|
| "No se encontró el cable serie" | Revisá que el cable esté enchufado y pasá el puerto a mano, por ejemplo `/dev/ttyUSB1` |
| "Permission denied" en Linux | Agregá tu usuario al grupo `dialout` o `uucp` (paso 1) |
| "No module named 'serial'" | Falta `pyserial` (paso 1) |
| "No apareció el bootloader" | Empujá la ficha hasta el fondo, apagá el radio del todo y repetí. Prendelo solo cuando lo pide |
| Se cortó mientras escribía | El arranque de Baofeng no se tocó: apagá el radio y corré el mismo comando |
| El radio no arranca después de instalar | Volvé a instalar, probá una versión anterior de `releases/` o volvé al de fábrica |
| "Falta respaldo-radio/…" | Falta el respaldo (paso 2) |
| "el radio ya tiene OpenRTX" al respaldar | El respaldo se hace con el firmware de fábrica puesto |
| No se oye el parlante con el cable puesto | Es normal: desenchufalo |
