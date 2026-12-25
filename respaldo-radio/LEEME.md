# Respaldo de fábrica del radio

Acá queda el respaldo de **tu** radio, que hace `tools/respaldar.py` ([guía](../docs/instalar.md)). Los `.bin` no se suben
a GitHub. Guardá otra copia fuera de esta PC: tienen la calibración de tu equipo, que no sirve para otro y no se recupera
de ningún lado.

| Archivo | Qué es |
|---|---|
| `program-1.bin`, `program-2.bin` | Memoria de programa, 1 MB: arranque y firmware de fábrica |
| `data-1.bin`, `data-2.bin` | Memoria de datos, 16 MB: canales, voces y calibración |
| `huellas.txt` | Huellas de tu respaldo. Las crea `respaldar.py` y tampoco se suben |
| `SHA256SUMS.txt` | Huellas del respaldo del radio de LW1EXU (2026-12-12, firmware de fábrica v1.01.048). Solo se usan si no hay `huellas.txt` |
