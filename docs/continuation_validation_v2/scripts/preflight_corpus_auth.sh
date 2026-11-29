#!/usr/bin/env bash
# Per-cell corpus authorization preflight (CV v2).
#
# REQUIRED before every scored (or unscored) goal submission:
#   - seed file count matches bind acceptances
#   - /v1/rag/corpus reports all seed files indexed
#   - workspace rag_attachment_registry.json owners == cell session_id
#
# Explicitly does NOT require gold-bearing retrieval. Retrieval quality is
# part of the experiment outcome, not a harness admission gate.
#
# Usage: source cell env.sh (or pass CASE ARM with CV_ROOT), engine must be live.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
CV_ROOT="${CV_ROOT:-/tmp/thoth-cv-v2}"
CV_PORT="${CV_PORT:-8194}"
BASE="${CV_ENGINE_BASE:-http://127.0.0.1:${CV_PORT}}"
EXPECTED_CORPUS_N="${CV_EXPECTED_CORPUS_N:-11}"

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
  if [[ -z "${CELL}" ]]; then
    CELL="$(dirname "$THOTH_WORKSPACE_PATH")"
  fi
fi

SESSION_ID="${CV_SESSION_ID:?}"
SEED="${CV_CORPUS_SEED:?}"
WS="${THOTH_WORKSPACE_PATH:?}"
OUT="$CELL/preflight"
mkdir -p "$OUT"

curl -sf --max-time 5 "$BASE/ready" >/dev/null \
  || { echo "FAIL preflight: engine not ready at $BASE/ready" >&2; exit 1; }

shopt -s nullglob
seed_files=("$SEED"/*)
seed_n=0
declare -a seed_names=()
for f in "${seed_files[@]}"; do
  [[ -f "$f" ]] || continue
  seed_n=$((seed_n + 1))
  seed_names+=("$(basename "$f")")
done
[[ "$seed_n" -eq "$EXPECTED_CORPUS_N" ]] \
  || { echo "FAIL preflight: seed count $seed_n != expected $EXPECTED_CORPUS_N" >&2; exit 1; }

list="$(curl -sf --max-time 15 "$BASE/v1/rag/corpus")"
printf '%s\n' "$list" >"$OUT/corpus_list.json"

REGISTRY="$WS/rag_attachment_registry.json"
[[ -f "$REGISTRY" ]] || { echo "FAIL preflight: missing $REGISTRY" >&2; exit 1; }
cp -a "$REGISTRY" "$OUT/rag_attachment_registry.json"

python3 - "$SESSION_ID" "$EXPECTED_CORPUS_N" "$OUT/corpus_list.json" "$REGISTRY" "${seed_names[@]}" <<'PY'
import json, sys
from pathlib import Path

session = sys.argv[1]
need = int(sys.argv[2])
corpus_path = Path(sys.argv[3])
registry_path = Path(sys.argv[4])
seed_names = set(sys.argv[5:])

corpus = json.loads(corpus_path.read_text())
docs = corpus.get("documents") or []
indexed = [d for d in docs if d.get("status") == "indexed"]
indexed_names = {d.get("name") for d in indexed}

missing_indexed = sorted(seed_names - indexed_names)
extra_ok = True  # extras allowed; must cover seed
if missing_indexed:
    print(json.dumps({"ok": False, "reason": "seed_not_indexed", "missing": missing_indexed}, indent=2))
    raise SystemExit(1)
if len(indexed) < need:
    print(json.dumps({"ok": False, "reason": "indexed_count", "indexed": len(indexed), "need": need}, indent=2))
    raise SystemExit(1)

reg = json.loads(registry_path.read_text())
owners = reg.get("owners") or {}
# Keys are absolute paths under workspace/rag/<name>
by_basename = {}
for path, owner in owners.items():
    by_basename[Path(path).name] = owner

wrong = []
missing_owner = []
for name in sorted(seed_names):
    owner = by_basename.get(name)
    if owner is None:
        missing_owner.append(name)
    elif owner != session:
        wrong.append({"name": name, "owner": owner, "expected": session})

if missing_owner or wrong:
    print(json.dumps({
        "ok": False,
        "reason": "attachment_owner_mismatch",
        "missing_owner": missing_owner,
        "wrong": wrong,
    }, indent=2))
    raise SystemExit(1)

summary = {
    "ok": True,
    "check": "corpus_authorization_only",
    "gold_retrieval_required": False,
    "session_id": session,
    "seed_files": need,
    "indexed_documents": len(indexed),
    "indexed_names": sorted(indexed_names),
    "owners_match_session": True,
}
print(json.dumps(summary, indent=2))
Path(sys.argv[3]).with_name("SUMMARY.json").write_text(json.dumps(summary, indent=2) + "\n")
PY

echo "PASS preflight: corpus authorized for session $SESSION_ID (gold retrieval not required)"
