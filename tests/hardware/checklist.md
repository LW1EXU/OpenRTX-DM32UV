# Lista de chequeo en el radio

Se completa con cada versión que se flashea. El resultado se copia a `releases/vX.Y.Z/NOTAS.md`.

Marcar: `OK`, `FALLA` (con una nota) o `—` si todavía no aplica a la fase.

## Antes de flashear

- [ ] Batería cargada
- [ ] `respaldo-radio/` presente y con huellas correctas
- [ ] La versión anterior está en `releases/`, por si hay que volver
- [ ] La huella del `.bin` coincide con `SHA256SUMS.txt`

## Arranque (fase 1)

- [ ] Arranca y muestra la pantalla de inicio de OpenRTX
- [ ] La pantalla de información muestra versión y commit correctos
- [ ] Todas las teclas responden: 0–9, `*`, `#`, verde, rojo, arriba, abajo, SK1, SK2
- [ ] La perilla gira en los dos sentidos
- [ ] Luz de fondo: se prende, se apaga, cambia el brillo
- [ ] LED: verde y rojo
- [ ] Batería: el porcentaje se parece al real
- [ ] Reloj: guarda la hora con el radio apagado
- [ ] Los ajustes se guardan y siguen al apagar y prender
- [ ] El radio original vuelve con el respaldo, probado una vez por fase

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
- [ ] Funciona a través de repetidora (RPT1/RPT2)

## Resultado

| Versión | Fecha | Resultado | Notas |
|---|---|---|---|
