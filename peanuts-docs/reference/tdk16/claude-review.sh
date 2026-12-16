#!/bin/sh
# Run in the dev16 checkout. The private variant embeds the owner's Drive URL.
set -eu
drive=${TDK_DRIVE_URL:-}
case "$drive" in
  ""|https://drive.google.com/drive/folders/*) ;;
  *) echo "Use a URL da pasta do Google Drive." >&2; exit 2 ;;
esac
root=$(git rev-parse --show-toplevel)
cd "$root"
guide=peanuts-docs/reference/tdk16/CLAUDE.md
test -r "$guide" || { echo "Abra a branch review/temporal-diagkit-dev16." >&2; exit 1; }
prompt=$(cat "$guide")
if [ -n "$drive" ]; then
  prompt="$prompt

Pasta privada para consulta autorizada
$drive"
fi
if [ "${1:-}" = "--print" ]; then printf '%s\n' "$prompt"; exit 0; fi
command -v claude >/dev/null || { echo "Claude Code indisponível. Use --print para copiar o roteiro em uma sessão privada." >&2; exit 1; }
exec claude "$prompt"
