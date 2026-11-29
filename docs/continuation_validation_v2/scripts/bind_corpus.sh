#!/usr/bin/env bash
# Bind CV v2 corpus_seed files into the cell session via POST /v1/rag/documents.
# Requires a live thoth-engine --serve for this cell workspace (THOTH_WORKSPACE_PATH).
# Usage: source cell env.sh first, or pass CASE ARM with CV_ROOT set.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
CV_ROOT="${CV_ROOT:-/tmp/thoth-cv-v2}"
CV_PORT="${CV_PORT:-8194}"
BASE="${CV_ENGINE_BASE:-http://127.0.0.1:${CV_PORT}}"

if [[ $# -ge 2 ]]; then
  CASE_ID="$1"
  ARM="$2"
  CELL="$CV_ROOT/cells/${CASE_ID}/${ARM}"
  # shellcheck disable=SC1090
  source "$CELL/env.sh"
else
  CELL="${CV_CELL:-}"
  if [[ -z "${THOTH_WORKSPACE_PATH:-}" || -z "${CV_SESSION_ID:-}" || -z "${CV_CORPUS_SEED:-}" ]]; then
    echo "Usage: CV_ROOT=... $0 <CV-0N> <A|B>   OR source env.sh then $0" >&2
    exit 2
  fi
fi

SESSION_ID="${CV_SESSION_ID:?}"
SEED="${CV_CORPUS_SEED:?}"
[[ -d "$SEED" ]] || { echo "Missing corpus seed: $SEED" >&2; exit 1; }

curl -sf --max-time 5 "$BASE/ready" >/dev/null \
  || { echo "Engine not ready at $BASE/ready" >&2; exit 1; }

if [[ -z "${CELL:-}" ]]; then
  CELL="$CV_ROOT/cells/_bind_anon"
fi
OUT_DIR="$CELL/bind"
mkdir -p "$OUT_DIR"
: >"$OUT_DIR/bind_log.jsonl"

shopt -s nullglob
files=("$SEED"/*)
[[ ${#files[@]} -gt 0 ]] || { echo "No corpus files in $SEED" >&2; exit 1; }

bound=0
for f in "${files[@]}"; do
  [[ -f "$f" ]] || continue
  name="$(basename "$f")"
  # JSON body via python for safe escaping
  body="$(python3 - "$f" "$name" "$SESSION_ID" <<'PY'
import json, sys
path, name, session = sys.argv[1], sys.argv[2], sys.argv[3]
content = open(path, encoding="utf-8").read()
print(json.dumps({"name": name, "content": content, "session_id": session}))
PY
)"
  resp="$(curl -sf --max-time 120 -X POST "$BASE/v1/rag/documents" \
    -H 'Content-Type: application/json' \
    -d "$body")"
  echo "$resp" | tee -a "$OUT_DIR/bind_log.jsonl" >/dev/null
  echo "bound $name -> $SESSION_ID"
  bound=$((bound + 1))
done

# Wait until corpus list shows indexed docs (async index may lag briefly).
deadline=$((SECONDS + 180))
while (( SECONDS < deadline )); do
  list="$(curl -sf --max-time 10 "$BASE/v1/rag/corpus" || true)"
  if python3 - "$list" "$bound" <<'PY'
import json, sys
raw, need = sys.argv[1], int(sys.argv[2])
try:
    o = json.loads(raw)
except Exception:
    sys.exit(1)
docs = o.get("documents") or []
indexed = sum(1 for d in docs if d.get("status") == "indexed")
sys.exit(0 if indexed >= need else 1)
PY
  then
    echo "$list" >"$OUT_DIR/corpus_list.json"
    echo "Corpus bind complete: $bound files for session $SESSION_ID"
    exit 0
  fi
  sleep 1
done

echo "FAIL: timed out waiting for indexed status; bound=$bound (see bind_log)" >&2
curl -sf --max-time 10 "$BASE/v1/rag/corpus" >"$OUT_DIR/corpus_list.json" || true
exit 1
