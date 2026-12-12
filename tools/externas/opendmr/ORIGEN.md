# Lector y grabador de OpenDMR

Copia sin cambios de la herramienta de respaldo de OpenDMR (Junqiang Shi, VA3BPF / BG8AM), la misma que se usó para
respaldar el radio y para instalar OpenDMR. `tools/flashear.py` la usa para escribir el firmware.

| Archivo | Qué es |
|---|---|
| `dm32_dump.py` | Del lado de la PC: el saludo con el bootloader interno del HR_C7000, la carga del lector y el protocolo |
| `dumper/dumper.bin` | El lector que corre en la RAM del radio (compilado de `dumper/dumper.c`) |
| `dumper/dumper.c`, `dumper.ld`, `build.sh` | Su código y cómo se compila |
| `LICENSE` | La licencia de OpenDMR |

Origen: `OpenDMR/tools/backup/` de la copia de OpenDMR en
`C:\Users\gaeta\Downloads\Baofeng_DM-32UV_Firmware_v1.01.048\Baofeng_DM-32UV_Firmware_v1.01.048\OpenDMR`, copiada el
2026-12-12.

Licencia: BSD de 3 cláusulas más una cuarta que **prohíbe el uso comercial** sin permiso del autor (ver `LICENSE`).
Este proyecto es personal y no comercial. Por esa cláusula estos archivos no se mezclan con el código GPL del firmware
y no se reparten con él: quedan acá, aparte, con su licencia.

Huellas SHA-256 de la copia:

```
c70ec9f6e6a036e99682553af3b59628d6c2989dd23549609bede49a847eeebc  dm32_dump.py
9ca5d6566f60958bb9eaf5e0dc6368117d27a897758d56a83b7af94daeec9150  LICENSE
732b03fc9722268bc1631d49df223c2c9d00f8ae50e9f7f081d3edf5f8cb46ff  dumper/build.sh
f81076c083c537d7165c5d76b98f48c00708b48cc026f4b46475372ea86acdaa  dumper/dumper.bin
dac6152b9a228d349c58572016cea859c6032d4b5747a0a2d6ad9c2413600ecb  dumper/dumper.c
76a11148181f53a384ed5096bc14443a372411ff289bee8bcf12dce44024134c  dumper/dumper.ld
```

Sin Pillow (o sin la fuente de OpenDMR, que no se copió) el radio muestra solo la barra de progreso, sin texto.
