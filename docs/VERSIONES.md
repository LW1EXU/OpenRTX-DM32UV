# Versiones y ramas

Desde 2026-12-13 se numeran **solo las versiones de firmware** (`v0.3.1`,
`v0.3.2`, …). Los antiguos "plan v4 / v5 / v6" eran planes de trabajo, no
versiones: ya no se usan como nombre de firmware.

## Versión de referencia: v0.3.1 (rama `main`)

`v0.3.0` + APRS TX en nivel 32 + banco por cable. **Todo funciona y está probado
en campo.** Es la base de todo cambio futuro.

Reglas para avanzar (pedido del usuario):

1. Un cambio por grabación, encima de la última versión que anda.
2. Solo builds normales para usar el equipo (nada de builds de diagnóstico en el
   uso diario: la diag v6 colgó el equipo al arrancar).
3. Cada cambio se prueba en el equipo antes del siguiente; preferir pruebas por
   cable (banco) a suposiciones.

## Historial

| Versión | Estado | Dónde |
|---|---|---|
| v0.1.0, v0.2.0-alpha.1 | históricas | `releases/` y etiquetas |
| v0.3.0 | estable, base de la actual | etiqueta `v0.3.0`, `releases/v0.3.0/` |
| **v0.3.1** | **referencia actual** | etiqueta `v0.3.1`, `releases/v0.3.1/` |

## Rama de archivo `experimental-v6` (no publicada)

Trabajo posterior a v0.3.0 que se hizo todo junto y resultó inestable en el
equipo (planes v5/v6). Se conserva para **rescatar piezas de a una**, cada una
como cambio propio sobre `main`:

- TX D-Star RF-A con tabla `bt50` (confirmado "muy bien" en campo).
- RX D-Star: cola anti-jitter + hilo reproductor; sin recorte (9 dB de margen).
- `dstarOk`/`lsfOk` limpios al cambiar de modo ("se queda recibiendo").
- Cola de eventos de UI con mutex y varios eventos por vuelta (teclas perdidas,
  cursor que salta).
- APRS TX por FM-RAM; herramientas de banco (`banco_digital`, `banco_tx.c`,
  `captura-af.py`); `docs/PLAN_V5.md`, `PLAN_V6.md`, `REVISION_V6.md`.
- **No rescatar** el monitor `sysdiag` (hilos de prioridad 0): colgó el equipo.

Pendiente detectado en la base: `radio_DM32UV.cpp` baja `rxSleeping` sin
despertar el FD6818 al pasar a TX/RX (no era la causa del APRS).
