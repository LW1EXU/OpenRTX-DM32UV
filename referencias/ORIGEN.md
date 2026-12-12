# Origen de las referencias

Código de otros proyectos, solo para consultar. No se compila ni se modifica. Para actualizar uno, se baja de nuevo
en una carpeta nueva y se anota acá.

| Carpeta | Repositorio | Commit | Fecha de descarga | Licencia | Para qué |
|---|---|---|---|---|---|
| `RadioFoundry/` | https://github.com/awkaplan/RadioFoundry (`main`) | `b4c6d8b10aee304593e2d830452d27410d718730` | 2026-12-12 | MIT | Pines del DM-32UV (`boards/`), driver del FD6818B, pantalla ST7789V |
| `dm32uv-qemu/` | https://github.com/awkaplan/dm32uv-qemu (`main`) | `6c1cbe1e497a2ce3fc5e1de5f9af5c4a17df4626` | 2026-12-12 | PolyForm Noncommercial 1.0.0 | Emulador del DM-32UV para probar sin flashear |

OpenRTX y miosix no están acá: son repositorios de trabajo, en `../firmware/` y `../miosix-kernel/`
([flujo de trabajo](../docs/flujo-de-trabajo.md)).

OpenDMR tampoco está copiado; ya está en
`C:\Users\gaeta\Downloads\Baofeng_DM-32UV_Firmware_v1.01.048\Baofeng_DM-32UV_Firmware_v1.01.048\OpenDMR`
(rama `develop` de https://github.com/va3bpf/OpenDMR). Se usa solo como documentación, salvo el traductor AMBE
([decisión 0004](../docs/decisiones/0004-licencias.md)).
