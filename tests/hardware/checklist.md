# Lista de chequeo en el radio

Se completa con cada versión que se flashea. El resultado se copia a `releases/vX.Y.Z/NOTAS.md`.

Marcar: `OK`, `FALLA` (con una nota) o `—` si todavía no aplica a la fase.

## Antes de flashear

- [ ] Batería cargada
- [ ] Pruebas del emulador pasan: `bash tests/qemu/correr-todo.sh`
- [ ] `tools\instalar-dm32uv.ps1 -Revisar` pasa (respaldo con huellas correctas, firmware bien)
- [ ] La versión anterior está en `releases/`, por si hay que volver
- [ ] La huella del `.bin` coincide con `SHA256SUMS.txt` (el instalador lo controla)

## Arranque (fase 1)

- [ ] Arranca y muestra la pantalla de inicio de OpenRTX
- [ ] Colores: el logo de inicio sale **naranja** (si sale celeste, el panel toma BGR: ver `docs/hardware.md`)
- [ ] La imagen ocupa la pantalla entera, derecha, sin bordes raros ni rayas
- [ ] La pantalla de información (Menú → Info) muestra la versión y el commit
- [ ] Todas las teclas responden: 0–9, `*`, `#`, verde, rojo, arriba, abajo, izquierda (P1), derecha (P2), SK1, SK2
- [ ] Perilla: a la derecha sube la frecuencia, a la izquierda baja
- [ ] Perilla: un paso (12,5 kHz) por cada clic, sin saltos ni pasos perdidos al girarla rápido
- [ ] Luz de fondo: se prende, se apaga con el tiempo de espera, y el brillo cambia de 5 % a 100 % sin parpadeo
- [ ] Luz del teclado: se prende y se apaga con la de la pantalla
- [ ] LED: verde y rojo (sin RF todavía puede no haber nada que los prenda: anotar `—`)
- [ ] Batería: el porcentaje se parece al real
- [ ] Reloj: guarda la hora con el radio apagado
- [ ] Ajustes: cambiar el brillo y la frecuencia, apagar con la perilla, prender: siguen igual
- [ ] Apagado: con la perilla se apaga del todo (no se reinicia)
- [ ] PTT: no pasa nada (no hay transmisión en la fase 1)
- [ ] El radio original vuelve con el respaldo (`tools\instalar-dm32uv.ps1 -Original`), probado una vez por fase

## FM (fase 2)

- [ ] Recibe una repetidora o baliza conocida en VHF
- [ ] Recibe en UHF
- [ ] Silenciador: abre y cierra en el nivel elegido
- [ ] CTCSS: abre solo con el tono correcto
- [ ] Transmite en baja potencia; otro equipo lo escucha limpio
- [ ] Frecuencia de transmisión correcta (medida o comprobada con otro equipo)
- [ ] Transmite en alta potencia (solo después de lo anterior)
- [ ] Canales cargados con el CPS de Baofeng aparecen bien

## M17 (fase 3)

- [ ] Recibe M17 de otro equipo, con indicativo
- [ ] Transmite M17; el otro equipo lo decodifica
- [ ] Audio claro en los dos sentidos

## D-Star (fase 4)

- [ ] Recibe D-Star, muestra indicativo y mensaje
- [ ] Transmite D-Star; el otro equipo lo decodifica
- [ ] Pitido al terminar: normal con CQCQCQ, agudo con la respuesta del hotspot, alarma con la primera llamada a tu indicativo
- [ ] Cortar la alarma con el PTT transmite enseguida; una señal que llega durante el pitido no se pierde
- [ ] Funciona a través de repetidora (RPT1/RPT2)

## Resultado

| Versión | Fecha | Resultado | Notas |
|---|---|---|---|
| v0.1.0 | 2026-12-12 | OK, Arranque | Colores (RGB), sentido de la perilla, ajustes guardados y apagado OK. Sin revisar: paso por clic, teclas una por una, luces, batería, reloj, PTT, `-Original` |
