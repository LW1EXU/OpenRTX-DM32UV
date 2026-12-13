#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Registra un paso estructurado en docs/BITACORA.md para continuidad entre
# sesiones y modelos de IA sin pérdida de contexto.
set -euo pipefail

PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BITACORA="$PROYECTO/docs/BITACORA.md"
BINARIO="$PROYECTO/build_dm32uv/openrtx_dm32uv.bin"

TIPO="CODE"
VERSION="v3"
TITULO=""
DETALLE=""
ARCHIVOS="-"
VERIFICACION="-"
SIGUIENTE="-"

while [ $# -gt 0 ]; do
    case "$1" in
        --tipo)         TIPO="${2:-CODE}"; shift 2 ;;
        --version)      VERSION="${2:-v3}"; shift 2 ;;
        --titulo)       TITULO="${2:-}"; shift 2 ;;
        --detalle)      DETALLE="${2:-}"; shift 2 ;;
        --archivos)     ARCHIVOS="${2:- -}"; shift 2 ;;
        --verificacion) VERIFICACION="${2:- -}"; shift 2 ;;
        --siguiente)    SIGUIENTE="${2:- -}"; shift 2 ;;
        -h|--help)
            echo "Uso: $0 --tipo CODE|BUILD|TEST|FLASH|CAMPO|PLAN --version v4 --titulo \"...\" --detalle \"...\" [--archivos \"...\"] [--verificacion \"...\"] [--siguiente \"...\"]"
            exit 0
            ;;
        *)
            echo "Argumento desconocido: $1" >&2
            exit 1
            ;;
    esac
done

if [ -z "$TITULO" ]; then
    echo "Error: falta --titulo" >&2
    exit 1
fi

mkdir -p "$(dirname "$BITACORA")"
if [ ! -f "$BITACORA" ]; then
    cat > "$BITACORA" <<'EOF'
# Bitácora Técnica Paso a Paso — OpenRTX DM-32UV

Registro cronológico e incremental de cada paso de diseño, código, compilación, verificación y prueba en campo.
Usar `tools/registrar-paso.sh` para agregar entradas nuevas.

---
EOF
fi

# Siguiente número secuencial PASO #NNN
ULTIMO="$(grep -oE '^## PASO #[0-9]+' "$BITACORA" | grep -oE '[0-9]+' | sort -n | tail -n 1 || true)"
if [ -z "$ULTIMO" ]; then
    NEXT_NUM=1
else
    NEXT_NUM=$((10#$ULTIMO + 1))
fi
PASO_ID="$(printf '%03d' "$NEXT_NUM")"
FECHA="$(date '+%Y-%m-%d %H:%M:%S %z')"

# Metadatos automáticos del binario y git
BIN_INFO="sin binario"
if [ -f "$BINARIO" ]; then
    SZ="$(stat -c '%s' "$BINARIO")"
    SHA="$(sha256sum "$BINARIO" | cut -c1-12)"
    BIN_INFO="${SZ} B (sha256:${SHA})"
fi

GIT_INFO="-"
if [ -d "$PROYECTO/.git" ]; then
    BR="$(git -C "$PROYECTO" rev-parse --abbrev-ref HEAD 2>/dev/null || echo '?')"
    HEAD_SHA="$(git -C "$PROYECTO" rev-parse --short HEAD 2>/dev/null || echo '?')"
    DIRTY="$(git -C "$PROYECTO" status --porcelain 2>/dev/null | wc -l | tr -d ' ')"
    GIT_INFO="repo:${BR}@${HEAD_SHA} (${DIRTY} modificados)"
fi

cat >> "$BITACORA" <<EOF

## PASO #${PASO_ID} | ${FECHA} | ${VERSION} | ${TIPO} — ${TITULO}

- **Contexto:** \`${GIT_INFO}\` | Binario: \`${BIN_INFO}\`
- **Detalle:** ${DETALLE}
- **Archivos:** ${ARCHIVOS}
- **Verificación:** ${VERIFICACION}
- **Siguiente paso:** ${SIGUIENTE}
EOF

echo "Registrado PASO #${PASO_ID} en $BITACORA"
