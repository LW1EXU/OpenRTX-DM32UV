# Publicar una versión

Las versiones son `vMAYOR.MENOR.PARCHE`, con `-alpha.N` si son de prueba. Se numera solo el firmware, no los planes.

## Pasos

0. Renovar los datos orbitales de fábrica: `python3 tools/satelites-keps.py --actualizar-firmware`.
1. Pasar los [tres niveles de prueba](compilar.md#los-tres-niveles-de-prueba) y probar ese mismo binario en el radio.
2. Crear `releases/vX.Y.Z/` con:
   - `openrtx-dm32uv-vX.Y.Z.bin`: el binario exacto que se probó. Recompilar da otra huella.
   - `SHA256SUMS.txt`: `sha256sum openrtx-dm32uv-vX.Y.Z.bin > SHA256SUMS.txt`
   - `NOTAS.md`: la primera línea es el título (`# vX.Y.Z: resumen`), y después qué cambia y qué se probó.
   - Capturas del emulador (`.png`), si hay.
3. Agregar la versión a [CHANGELOG.md](../../CHANGELOG.md), a [VERSIONES.md](../VERSIONES.md), a
   [releases/LEEME.md](../../releases/LEEME.md) y al README si pasa a ser la de referencia.
4. Unir todo a `main`.
5. Revisar y publicar:

   ```bash
   bash tools/publicar-release.sh --revisar vX.Y.Z
   bash tools/publicar-release.sh vX.Y.Z
   ```

El script controla la huella y las notas, crea la etiqueta, la sube y publica la release con sus archivos. Usa
[GitHub CLI](https://cli.github.com/) y solo publica si la sesión es la de `LW1EXU`, así la release sale a su nombre.

## Autoría en Git

Una sola vez en cada PC, dentro del repositorio:

```bash
git config user.name "LW1EXU"
git config user.email "81482983+LW1EXU@users.noreply.github.com"
```

Con esa dirección GitHub asocia los commits a la cuenta sin mostrar un correo personal. Los commits no llevan
`Co-Authored-By` de herramientas.
