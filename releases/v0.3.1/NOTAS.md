# v0.3.1: v0.3.0 + APRS TX que decodifica en todos los receptores + banco por cable

Versión de referencia del proyecto: todo funciona (FM, D-Star, M17, APRS RX/TX,
AM banda aérea). Es la **v0.3.0 con un solo arreglo de comportamiento** más una
herramienta de pruebas.

| | |
|---|---|
| Archivo | `openrtx-dm32uv-v0.3.1.bin`, 308 664 bytes (76 sectores de 4 KB), se escribe desde `0xC000` |
| SHA-256 | `87d7a8cf0d3f90c26e49b9e845e31557fabb23bcf22f06d11ad36fa574736e80` |
| Base | etiqueta `v0.3.0` (`ab66472`) |
| Probada en campo | 2026-12-13, placa RF-A, por LW1EXU |

## Cambios respecto de v0.3.0

- **APRS TX: nivel del tono 66 → 32.** La v0.3.0 transmitía con demasiada
  desviación: un DM-32UV con OpenDMR (filtro angosto) decodificaba ~3 de cada 20
  beacons. Banco por cable contra ese receptor: niveles 20–45 decodifican 12/12,
  55 y 90 ninguno. Con 32, beacons reales desde el menú: todos decodificados.
  Los receptores de filtro ancho los oyen bien en todos los niveles.
- **Modo banco por cable (pruebas):** el equipo acepta órdenes de texto por el
  cable de programación (`PING`, `TX n= g1= g2= pre= tail= car= len= f= p=`) y
  transmite un paquete de estado `>BANCO #n` sin digipeaters, respondiendo con
  estadísticas de tiempos. Solo bandas de aficionado, potencia ≤ 1 W. Enviar los
  bytes despacio (4 cada 60 ms): la UART comparte pin con el PTT y se vacía cada
  ~25 ms. No agrega hilos.

## Verificación

- Nivel 1 (Catch2): 13/13. Nivel 3 (QEMU): 4/4.
- Campo: 47 paquetes de banco + beacons reales desde el menú.

## Nota sobre la reproducibilidad

El binario incluye la fecha de compilación y rutas de archivo: recompilar el
mismo código da otra huella. Este es el binario exacto grabado y probado.
