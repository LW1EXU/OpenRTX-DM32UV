# Banco por cable

- `banco.py "<orden>" [seg]`: manda una orden (PING, TX, DS, DTX, STOP, EST) por /dev/ttyUSB0 y muestra la respuesta BANCO. Envía de a 4 bytes cada 60 ms (la UART comparte pin con el PTT).
- `estres-dstar.sh [N]`: N pasadas DTX de 10 s con EST después de cada una; avisa si la UI se congela.

Ver `releases/v0.3.1/NOTAS.md` para la sintaxis de TX.
