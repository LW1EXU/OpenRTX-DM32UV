# Compilar y probar

Todo se hace en Linux (o en Windows con WSL2), desde la raíz del repositorio. No hay submódulos.

## Preparar el entorno (una sola vez)

| Qué | Comando | Para qué |
|---|---|---|
| Paquetes de Ubuntu | `sudo bash tools/instalar-dependencias.sh` | Todo lo demás |
| `radio_tool` | `bash tools/radio-tool.sh` | Lo exige OpenRTX al configurar |
| Compilador `csky-miosix-elf` 15.2.0 | `bash tools/armar-compilador.sh` | Compilar para el radio. Alrededor de una hora y 20 GB libres |
| Emulador del DM-32UV | `bash tools/armar-qemu.sh` | Pruebas de nivel 3 |

El compilador queda en `~/toolchains` y el emulador en `~/herramientas`. Los scripts también los buscan en una carpeta
`herramientas/` al lado del repositorio.

## Los tres niveles de prueba

Ningún cambio llega al radio sin pasar los tres.

| Nivel | Comando | Qué prueba |
|---|---|---|
| 1 | `bash tools/emulador.sh pruebas` | Interfaz y lógica en la PC, con las pruebas unitarias |
| 2 | `bash tools/compilar-dm32uv.sh` | Que compile para el radio. Deja `build_dm32uv/openrtx_dm32uv.bin` |
| 3 | `bash tests/qemu/correr-todo.sh` | Arranque, teclas, ajustes y modos en el emulador |

Para abrir la interfaz en la PC: `bash tools/emulador.sh dm32uv`.

Después sigue la [lista de chequeo en el radio](../../tests/hardware/checklist.md). El binario recién compilado se instala
con `bash tools/instalar-dm32uv.sh`, sin indicar archivo.

## Banco de audio D-Star

Después de tocar algo de `firmware/openrtx/src/protocols/DSTAR/`:

```bash
python3 tests/dstar/banco.py --contra v0.4.4
```

Mide en la PC la voz que sale del codificador y la compara con otra versión. Falla si la calidad bajó. La primera vez baja
voces y herramientas de comparación a `~/.cache/banco-dstar`. No cubre los chips de radio ni el parlante.

`tests/dstar/grabar-mic.py` graba por el cable lo que entrega el micrófono del radio. **Transmite de verdad**: usarlo con
potencia mínima y en una frecuencia libre.

## Seguridad

1. Nunca escribir la memoria de programa por debajo de `0xC000` (arranque de Baofeng).
2. Nunca escribir la memoria de datos fuera de `0xFE0000–0xFEFFFF`. La calibración es de solo lectura.
3. Nunca subir a GitHub los `.bin` de `respaldo-radio/`.
