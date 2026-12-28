# Continuar el proyecto

Punto de partida para seguir en otra herramienta (Google Antigravity u otra) sin ver las conversaciones anteriores.
El dueño del proyecto es **Santiago Vahnovan (Gae), LW1EXU**, creador del fork.

Foto del **2026-12-27 a las 5:50 de Argentina**. Primero las [reglas que no se rompen](../AGENTS.md), después esto y el [plan](PLAN.md).

Cómo leer los estados: **radio** es que Gae lo probó en su handy. **PC** es que pasó pruebas unitarias, compilación o
emulador. **Deducido** es una conclusión nuestra sin comprobar.

## En qué quedó todo

- **Estable y publicada: v0.4.6**, en `main`. Gae la usó en D-Star y dijo que funciona perfecto (radio).
- **Candidata a v0.4.7: rama `prueba-conjunta`, commit `0fa9934`.** Es la v0.4.6 con los pull requests 6 a 10. En pantalla
  dice `v0.4.6-21-g0fa9934`. Se grabó y verificó en el handy (374 472 bytes); falta terminar las pruebas de uso.
- **El handy tiene puesta una versión de medición de D-Star, no la candidata.** No es para uso diario: cambia el nivel de
  modulación en cada PTT. En pantalla dice `v0.4.6-22-g` y otro código, o termina en `-dirty`. **Hay que volver a cargar
  `prueba-conjunta`.** La medición ya terminó.
- **v0.5.0, primera parte: pull request 11.** Pasó todo en la PC, nunca se grabó en el radio. Gae pidió pausarla: ver [qué falta](desarrollo/plan-v0.5.0.md).
- **Revisión semanal de código (lunes):** activa. Corrió el 2026-12-28 y sus arreglos están en el PR 10. No pasa sola a otra
  herramienta.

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

**1. Volver a cargar la candidata** (`prueba-conjunta`, `0fa9934`) en el handy, con el sí de Gae y
[este procedimiento](#cargar-el-handy).

**2. Hacer con Gae la lista de la [v0.4.7](PLAN.md#v047-cerrar-lo-que-está-en-prueba).** Es lo único que falta antes de
publicarla.

El nivel de modulación de D-Star **queda como está**. Resultado de la medición en el radio (errores, menos es mejor):

| Nivel | 115 % | 100 % (actual) | 85 % | 70 % | Con el ajuste de fábrica |
|---|---|---|---|---|---|
| Errores | 0,5 % | 0,5 a 0,8 % | 1,4 % | 3,2 % | No se recibió |

Bajarlo empeora, y subirlo no mostró una mejora clara. Puede quedar alguna letra cambiada en el mensaje, que no lleva
corrección de errores. Para retomarlo hace falta medir la desviación con un instrumento. El detalle está en el paso #033
de la bitácora del PR 9. El parche `barrido-desviacion.patch` es solo para medir y nunca va en una versión publicada.

**3. Publicar la v0.4.7** cuando Gae lo pida.
   - Conviene llevar `prueba-conjunta` a `main` con un solo pull request: ya tiene resueltos los choques entre los PR 6 a
     10. Unirlos de a uno obliga a resolverlos otra vez.
   - Se publica el mismo binario que se probó, con [estos pasos](desarrollo/publicar.md).

**4. Retomar la v0.5.0.** Traer `main` (ya con la v0.4.7) a la rama del PR 11. Los choques
ya se resolvieron una vez: [archivo por archivo](desarrollo/plan-v0.5.0.md#unión-con-prueba-conjunta), con un parche de
guía que **no se graba en el radio**. En la bitácora se conservan todas las entradas y se renumeran las repetidas (varias
ramas usaron #031 y #032).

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

- Las pruebas del emulador fallan a veces en máquinas lentas o si se corren varias a la vez. Correr sola la que falló antes
  de culpar al código. Una falla que se repite es una falla.
- `tests/qemu/ajustes.sh` fallaba en PC lentas, **también con la v0.4.6 publicada**: los tiempos no alcanzaban y a veces
  capturaba la pantalla de inicio después de apagar. Era la prueba, no el firmware. Está corregida acá, y en una PC lenta
  se corre con `DM32_LENTO=2 bash tests/qemu/ajustes.sh`. Las ramas de los PR 6 a 11 tienen la prueba vieja hasta unirse
  con `main`.
- El emulador no recibe D-Star, no reproduce los pitidos y no dice nada sobre RF ni audio real.
- El mismo código compilado en dos equipos puede dar huellas distintas. Se publica el archivo que se probó, sin recompilar.
- `radio_tool` pasó a Rust en su repositorio y rompía la preparación de una PC nueva. Quedó fijado en su última versión
  con CMake (`firmware/subprojects/radio_tool.wrap`).
- Agregar un campo a `settings_t` cambia lo que se guarda en el handy. Hay pocos bytes libres: leer los controles de
  `nvmem_DM32UV.c` antes.
