# Respaldo de fábrica del radio

**No borrar nunca. Es solo de este radio:** tiene su calibración, que no sirve para otro equipo y no se puede
recuperar de ningún otro lado.

Leído el 2026-12-12, con el firmware de fábrica de Baofeng v1.01.048, por el cable serie a 250000 baudios. Cada
memoria se leyó dos veces y las dos copias son idénticas.

| Archivo | Qué es |
|---|---|
| `program-1.bin`, `program-2.bin` | Memoria de programa, 1 MB: bootloader y firmware de fábrica |
| `data-1.bin`, `data-2.bin` | Memoria de datos, 16 MB: codeplug, voces y calibración |
| `SHA256SUMS.txt` | Huellas para comprobar que no se dañaron |

La copia original está en `C:\Users\gaeta\Downloads\Baofeng_DM-32UV_Firmware_v1.01.048\Baofeng_DM-32UV_Firmware_v1.01.048\backup-DM32UV`.
Conviene tener una tercera copia en otro disco o fuera de esta PC (por ejemplo un pendrive), ya que el proyecto no se
sincroniza con la nube.
