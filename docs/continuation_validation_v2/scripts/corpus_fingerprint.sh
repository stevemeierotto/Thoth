#!/usr/bin/env bash
# Print SHA-256 fingerprint of the sorted corpus tree (freeze row).
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
CORPUS="$ROOT_DIR/corpus"
tmp="$(mktemp)"
(
  cd "$CORPUS"
  find . -type f | sort | while read -r f; do
    sha256sum "$f"
  done
) > "$tmp"
sha256sum "$tmp" | awk '{print $1}'
rm -f "$tmp"
