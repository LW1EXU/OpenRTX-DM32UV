# Versiones y ramas

Se numeran **solo las versiones de firmware** (`v0.3.1`, `v0.3.2`, `v0.4.0`, `v0.4.1`, …).

## Reglas de desarrollo por versiones

1. Un cambio cohesivo y verificable por versión, encima de la última versión estable; mejoras y ajustes de campo sobre una versión mayor salen como sub-updates (`v0.4.1`, `v0.4.2`, …).
2. Solo builds normales para uso diario (sin monitores de diagnóstico de prioridad 0 que puedan bloquear el sistema).
3. Pasar siempre los 3 niveles de verificación (Catch2 + C-SKY + QEMU `pad_conflict=0`) y esperar confirmación del usuario antes de flashear.
4. Licencia 100% limpia (`GPL-3.0-or-later`): toda implementación inspirada en OpenDMR es *clean-room* sobre estándares públicos (JARL D-STAR STD 7.0, SGP4).

## Historial y Roadmap

| Versión | Estado | Alcance | Dónde |
|---|---|---|---|
| `v0.1.0`, `v0.2.0-alpha.1`, `v0.3.0` | históricas | Port inicial + Plan v4 consolidado | `releases/` y etiquetas |
| `v0.3.1` | confirmada en campo | `v0.3.0` + APRS TX DDS nivel 32 + banco por cable | etiqueta `v0.3.1`, `releases/v0.3.1/` |
| `v0.3.2` | usada en el handy, anduvo | Fixes base (`wakeFdIfSleeping`, `dstarOk`/`lsfOk`, cola UI con mutex) + `retuneFast` en vivo | etiqueta `v0.3.2`, `releases/v0.3.2/` |
| `v0.4.0` | usada en el handy, anduvo | Reemplazo completo *clean-room* GPLv3 de D-Star (GMSK BT=0.5, Viterbi soft, AMBE-2400 en hilo dedicado) + Modalidad completa de Satélites (SGP4, pases, radar polar, Doppler RX/TX + RIT perilla, `SatStore` en `0xFE8000`, script USB TLE/RTC, ISS APRS) | etiqueta `v0.4.0`, `releases/v0.4.0/` |
| `v0.4.1` | usada en el handy, anduvo | SGP4 precisión Vallado (`A3OVK2`), predictor 48 h (paso seguro + bisección 12 iter + pase en descenso + MEO), orden estricto por próximo pase + cuenta regresiva en vivo + `Pass HH:MM-HH:MM`, TLEs reales CelesTrak + guarda `NO RTC!` | etiqueta `v0.4.1`, `releases/v0.4.1/` |
| `v0.4.2` | usada en el handy, anduvo | Menú Satélites instantáneo: caché completa de 1 h (lista + `sat_pass_t`/arco), apertura y retorno `ESC` en 0 ms, `sgp4_sin_el_fast` (~10× más rápido en C-SKY sin FPU) y deduplicación por NORAD | etiqueta `v0.4.2`, `releases/v0.4.2/` |
| `v0.4.3` | usada en el handy, anduvo | Fix jitter GPS en Satélites: enclavamiento GPS anti-jitter + actualización automática de ubicación/pases cada **25 min** + actualización manual con `*` | etiqueta `v0.4.3`, `releases/v0.4.3/` |
| `v0.4.4` | usada en el handy, anduvo | Calibración audio TX D-Star AMBE-2400: escala 0 dB `logAmp` sin saturación `b[2]=62`, detector voicing armónico-vs-valle con histéresis, pitch anti-octava, hangover silencio 120 ms, HPF mic 79 Hz y AGC por RMS | etiqueta `v0.4.4`, `releases/v0.4.4/` |
| `v0.4.5` (igual a `v0.4.5-alpha.1`) | usada en el handy, anduvo | Codificador de voz D-Star nuevo con realce de agudos, banco de audio en la PC (`tests/dstar/`) y comandos `MIC` | etiqueta `v0.4.5`, `releases/v0.4.5/` |
| **`v0.4.6`** | **recomendada, actual en `main`** | Voz de D-Star con las reglas del chip DVSI, al transmitir y al recibir | etiqueta `v0.4.6`, `releases/v0.4.6/` |
| `v0.4.7+` | próximo | Sub-updates quirúrgicas según pruebas en campo de D-Star y Satélites | planificado |
| `v0.5.0+` | backlog | Banco M17, RDA5807M WFM, Bandscope RSSI, Escáner VFO/CTCSS-DCS, VOX/Memorias | backlog |

## Ramas de archivo

- `experimental-v6`: trabajo experimental anterior sobre `v0.3.0` (no publicada).
- `archivo/dstar-viejo-v0.3.2dev`: commits post-`v0.3.1` sobre el stack D-Star anterior preservados antes de reiniciar limpio desde `v0.3.1`.
