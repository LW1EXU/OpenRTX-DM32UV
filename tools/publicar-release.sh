#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Publica en GitHub una versión ya preparada en releases/ (docs/desarrollo/publicar.md).
#
# Uso:
#   bash tools/publicar-release.sh --revisar vX.Y.Z    solo los controles
#   bash tools/publicar-release.sh vX.Y.Z
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
DUENO="LW1EXU"
REPO="$DUENO/OpenRTX-DM32UV"

REVISAR=0
if [ "${1:-}" = "--revisar" ]; then REVISAR=1; shift; fi
VERSION="${1:-}"
error() { echo "Error: $*" >&2; exit 1; }

[[ "$VERSION" =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-[a-z]+\.[0-9]+)?$ ]] || error "falta la versión, por ejemplo v0.3.2"
CARPETA="releases/$VERSION"
BIN="openrtx-dm32uv-$VERSION.bin"
for f in "$BIN" SHA256SUMS.txt NOTAS.md; do
    [ -s "$CARPETA/$f" ] || error "falta $CARPETA/$f"
done
grep -q " \*\?$BIN\$" "$CARPETA/SHA256SUMS.txt" || error "SHA256SUMS.txt no tiene la huella de $BIN"
(cd "$CARPETA" && sha256sum -c SHA256SUMS.txt)
TITULO="$(head -1 "$CARPETA/NOTAS.md" | sed -n 's/^# //p')"
[ -n "$TITULO" ] || error "la primera línea de NOTAS.md tiene que ser '# $VERSION: resumen'"
grep -qF "[${VERSION#v}]" CHANGELOG.md || error "CHANGELOG.md no tiene la versión ${VERSION#v}"
[ -z "$(git status --porcelain -- "$CARPETA" CHANGELOG.md)" ] || error "hay cambios de la versión sin commitear"
echo "Título: $TITULO"

if [ "$REVISAR" -eq 1 ]; then
    echo "Controles bien. (--revisar: no se publicó nada)"
    exit 0
fi

command -v gh >/dev/null || error "falta GitHub CLI (https://cli.github.com/)"
USUARIO="$(gh api user --jq .login)" || error "iniciá sesión con: gh auth login"
[ "$USUARIO" = "$DUENO" ] || error "la sesión de GitHub es de $USUARIO, no de $DUENO"

git fetch -q origin main --tags
if ! git rev-parse -q --verify "refs/tags/$VERSION" >/dev/null; then
    [ "$(git rev-parse HEAD)" = "$(git rev-parse origin/main)" ] || error "la etiqueta se crea sobre main al día"
    git tag -a "$VERSION" -m "$TITULO"
fi
git push origin "refs/tags/$VERSION"

ARCHIVOS=("$CARPETA/$BIN" "$CARPETA/SHA256SUMS.txt")
for f in "$CARPETA"/*.png "$CARPETA/pruebas-emulador.txt"; do
    [ -e "$f" ] && ARCHIVOS+=("$f")
done
OPCIONES=()
[[ "$VERSION" == *-* ]] && OPCIONES+=(--prerelease)
gh release create "$VERSION" "${ARCHIVOS[@]}" --repo "$REPO" --verify-tag \
    --title "$TITULO" --notes-file "$CARPETA/NOTAS.md" ${OPCIONES[@]+"${OPCIONES[@]}"}
