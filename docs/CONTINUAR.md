# Continuar el proyecto

Punto de partida para seguir en otra herramienta (Google Antigravity u otra) sin ver las conversaciones anteriores.
Foto del **2026-12-27 a las 5:45 de Argentina**. Primero las [reglas que no se rompen](../AGENTS.md), después esto y el [plan](PLAN.md).

Cómo leer los estados: **radio** es que Gae lo probó en su handy. **PC** es que pasó pruebas unitarias, compilación o
emulador. **Deducido** es una conclusión nuestra sin comprobar.

## En qué quedó todo

- **Estable y publicada: v0.4.6**, en `main`. Gae la usó en D-Star y dijo que funciona perfecto (radio).
- **Candidata a v0.4.7: rama `prueba-conjunta`, commit `0fa9934`.** Es la v0.4.6 con los pull requests 6 a 10. En pantalla
  dice `v0.4.6-21-g0fa9934`. Se grabó y verificó en el handy (374 472 bytes); falta terminar las pruebas de uso.
- **Medición en curso:** a las 5:42 se estaba grabando en el handy una versión de medición de D-Star, que **no es para uso
  diario**: cambia el nivel de modulación en cada PTT. En pantalla dice `v0.4.6-22-g` y otro código, o termina en `-dirty`.
  Al terminar hay que volver a `prueba-conjunta`.
- **v0.5.0, primera parte: pull request 11.** Pasó todo en la PC, nunca se grabó en el radio. Gae pidió pausarla.

La versión que tiene el handy se lee en la pantalla de información. Si no coincide con lo que dice acá, preguntale a Gae.

## Ramas y pull requests

Todos salen de la v0.4.6 y siguen abiertos. **Ninguno se une sin que Gae lo pida.**

| PR | Rama (`claude/project-thread-…`) | Qué trae | Radio | En `prueba-conjunta` |
|---|---|---|---|---|
| [6](https://github.com/LW1EXU/OpenRTX-DM32UV/pull/6) | `79d4x5` | D-Star al recibir: voz nueva, señales débiles y PTT cortos | Grabado, falta que Gae opine de la recepción | Sí |
| [7](https://github.com/LW1EXU/OpenRTX-DM32UV/pull/7) | `txfzle` | APRS Smart Beacon por velocidad y giros; descarta posición vieja | Falta la prueba en auto | Sí |
| [8](https://github.com/LW1EXU/OpenRTX-DM32UV/pull/8) | `kn9swr` | Pitidos de espera estilo Icom; avisos de TOT y canal ocupado | Pitidos **aprobados por Gae**. TOT y canal ocupado, sin probar | Sí |
| [9](https://github.com/LW1EXU/OpenRTX-DM32UV/pull/9) | `9w1dzp` | Carga de RPT1/RPT2 y corrección del bit de paridad de D-Star | Errores de 1,7–2,1 % a 0,5–0,6 % **medido**. RPT sin confirmar | Sí, salvo el parche de medición |
| [10](https://github.com/LW1EXU/OpenRTX-DM32UV/pull/10) | `bu91fg` | Revisión de código: 8 arreglos (M17, FM, satélites, doble escucha) | Falta confirmar | Sí |
| [11](https://github.com/LW1EXU/OpenRTX-DM32UV/pull/11) | `9rc9cx` | v0.5.0: menús en español, pantallas nuevas, satélites, batería, créditos | Sin probar | **No** |

Ramas que no se tocan: `experimental-v6` y `archivo/dstar-viejo-v0.3.2dev` (archivo). `qd68ez` y `w67jkf` ya están en
`main`. Los repositorios `OpenRTX-DM32UV-firmware` y `OpenRTX-DM32UV-miosix` están archivados: no se usan.

## Próximo paso concreto

**1. Terminar la medición de D-Star.** Gae hace 10 transmisiones de 5 segundos en potencia baja por el hotspot, sin apagar
el handy entre una y otra. Cada una sale con un sufijo distinto, en este orden: `D100`, `D115`, `D085`, `D070`, `B062`,
`B055`, `B050`, `B045`, `B035`, `B010`. En el registro del hotspot (WPSD) se miran `RF end of transmission` (BER) y
`RF slow data text` (mensaje).
   - Se busca por qué el mensaje llega al reflector con una letra cambiada (`OpenZTX DM-32UV`). La frecuencia ya se descartó:
     300 Hz arriba dio 3,0 %, 300 Hz abajo 1,5 % y la normal 0,5 %. Se sospecha del nivel de modulación (deducido).
   - Si un nivel da claramente menos errores, se fija ese valor en la rama del PR 9, en `hrc7000_dm32.cpp`. El parche
     `tests/dstar/barrido-desviacion.patch` muestra dónde y qué significa cada sufijo. Si son parecidos, no se toca.
   - **El parche es solo para medir y nunca va en una versión publicada.**

**2. Volver a la candidata** (`prueba-conjunta`, con el nivel nuevo si hubo) y hacer con Gae la lista de la
[v0.4.7](PLAN.md#v047-cerrar-lo-que-está-en-prueba).

**3. Publicar la v0.4.7** cuando Gae lo pida.
   - Conviene llevar `prueba-conjunta` a `main` con un solo pull request: ya tiene resueltos los choques entre los PR 6 a
     10. Unirlos de a uno obliga a resolverlos otra vez.
   - Se publica el mismo binario que se probó, con [estos pasos](desarrollo/publicar.md).

**4. Retomar la v0.5.0.** Traer `main` (ya con la v0.4.7) a la rama del PR 11. Choca en `ui.c`, `ui_menu.c`, `ui_sat.c`,
`sat_tracker.c`, `threads.c`, `meson.build`, `manual.md`, `ESTADO_ACTUAL.md`, `BITACORA.md` y `CHANGELOG.md`. Al resolver:
   - Conservar los arreglos de satélites del PR 10 **y** los del PR 11: tocan las mismas funciones. Leer los dos antes.
   - No pisar en `settings.h` los bits `dstar_standby` (PR 8) ni `aprs_smart`.
   - Pasar a español los textos que vienen de la conjunta, como `Stby Beep` y `No GPS`.
   - En la bitácora se conservan todas las entradas y se renumeran las repetidas (varias ramas usaron #031 y #032).

## Cargar el handy

Solo con el "sí" de Gae para esa grabación y los 3 niveles pasados.

1. Pedirle a Gae que **apague el handy y conecte el cable**. Esperar que lo confirme por escrito.
2. Controlar que `/dev/ttyUSB0` exista y esté libre, y revisar el archivo. Esto no escribe nada:
   `bash tools/instalar-dm32uv.sh --revisar archivo.bin`. Se corre desde la carpeta que tiene los `.bin` de
   `respaldo-radio/`; sin ellos el instalador se niega, y está bien que se niegue.
3. Grabar: `bash tools/instalar-dm32uv.sh archivo.bin /dev/ttyUSB0`. El instalador pide escribir `SI`: es la confirmación
   de Gae.
4. Cuando aparece `>>> PRENDÉ EL RADIO AHORA`, **avisarle a Gae en ese momento**. Tiene 5 minutos y no toca teclas. La
   pantalla negra es normal.
5. Está bien solo si termina en `Listo: escrito y comparado`. Recién ahí Gae apaga, desconecta y prende.
6. Si falla, copiar el error textual y reintentar una sola vez. El arranque de Baofeng no se toca, así que se puede volver a
   empezar. Para volver atrás: el binario de la v0.4.6 en `releases/v0.4.6/` o `--original` (firmware de fábrica).
7. Anotar versión, commit y huella con `tools/registrar-paso.sh --tipo FLASH`.

Con el cable puesto, el PTT y el parlante no funcionan bien: comparten la línea. Hay que desconectarlo para probar.

## Empezar en Antigravity

1. Abrir como carpeta de trabajo **la raíz de `OpenRTX-DM32UV`**, no la carpeta que la contiene. Antigravity carga solo el
   `AGENTS.md` de la carpeta abierta y de las de arriba, hasta la raíz del repositorio. No busca en subcarpetas
   ([documentación](https://antigravity.google/docs/customization-discovery/)).
2. Configurar permisos ([documentación](https://antigravity.google/docs/permissions.md)). En la aplicación: **Settings >
   Permissions > Tool permissions > Terminal commands**. Agregar `*` como **Ask**, para que pida permiso antes de cada
   comando, y como **Deny** `rm -rf`, `git push --force`, `git reset --hard` y `git clean`. En la versión de terminal se
   hace con `/permissions`. Los bloqueos comparan el comienzo del comando, así que no reemplazan leer lo que pide.
3. `git status` y `git fetch`. Si hay cambios sin guardar, mirarlos y preguntar: no descartarlos.
4. Primer mensaje sugerido:

   > Leé completo `AGENTS.md`, `docs/CONTINUAR.md`, `docs/PLAN.md` y `docs/FILOSOFIA.md`. No cambies nada todavía.
   > Decime en diez líneas qué versión está publicada, qué hay en prueba, qué falta probar en el radio y cuál es el
   > próximo paso. Después nombrame las diez cosas que no se hacen nunca.

   Si contesta mal alguna, no conviene dejarlo trabajar solo.
5. Darle una tarea por vez, con el criterio de "terminado" que figura en el plan.

## Trampas conocidas

- Las pruebas del emulador fallan a veces en máquinas lentas o si se corren varias a la vez. Correrlas solas y repetir la que
  falló antes de culpar al código. Una falla que se repite es una falla.
- El emulador no recibe D-Star, no reproduce los pitidos y no dice nada sobre RF ni audio real.
- El mismo código compilado en dos equipos puede dar huellas distintas. Se publica el archivo que se probó, sin recompilar.
- `radio_tool` pasó a Rust en su repositorio y rompía la preparación de una PC nueva. Quedó fijado en su última versión
  con CMake (`firmware/subprojects/radio_tool.wrap`).
- Agregar un campo a `settings_t` cambia lo que se guarda en el handy. Hay pocos bytes libres: leer los controles de
  `nvmem_DM32UV.c` antes.
