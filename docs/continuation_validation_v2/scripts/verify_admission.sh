#!/usr/bin/env bash
# Disposable verification for CV v2 corpus authorization.
# Checks: (1) session-bound admission, (2) gold-bearing retrieval for bound session,
#          (3) cross-session isolation (unbound session sees no gold chunks).
# Does NOT run the full 12-cell experiment. Does NOT touch production agent_workspace.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
REPO_ROOT="$(cd "$ROOT_DIR/../.." && pwd)"
ENGINE_BIN="${ENGINE_BIN:-$REPO_ROOT/build/debug/external/basic_agent/thoth-engine}"
CV_PORT="${CV_PORT:-8195}"
BASE="http://127.0.0.1:${CV_PORT}"
CASE_ID="${1:-CV-01}"
ARM="${2:-A}"

# Never reuse CV v1 sealed run_artifacts as CV_ROOT (read-only / wrong tree).
if [[ -z "${CV_ROOT:-}" || "$CV_ROOT" == *continuation_validation_v1* ]]; then
  CV_ROOT="/tmp/thoth-cv-v2-verify-$$"
fi

export CV_ROOT CV_PORT

cleanup() {
  if [[ -n "${ENGINE_PID:-}" ]] && kill -0 "$ENGINE_PID" 2>/dev/null; then
    kill -TERM "$ENGINE_PID" 2>/dev/null || true
    wait "$ENGINE_PID" 2>/dev/null || true
  fi
}
trap cleanup EXIT

echo "=== CV v2 verify_admission ==="
echo "CV_ROOT=$CV_ROOT ENGINE_BIN=$ENGINE_BIN CASE=$CASE_ID/$ARM"

[[ -x "$ENGINE_BIN" ]] || { echo "Missing engine: $ENGINE_BIN" >&2; exit 1; }
curl -sf --max-time 5 http://127.0.0.1:8081/health >/dev/null \
  || { echo "Embed server :8081 required for ingest embeddings" >&2; exit 1; }
curl -sf --max-time 5 http://127.0.0.1:8082/health >/dev/null \
  || { echo "Chat server :8082 required for goal retrieval probe" >&2; exit 1; }

"$ROOT_DIR/scripts/prepare_cell.sh" "$CASE_ID" "$ARM"
CELL="$CV_ROOT/cells/${CASE_ID}/${ARM}"
# shellcheck disable=SC1090
source "$CELL/env.sh"
SESSION_A="$CV_SESSION_ID"
SESSION_B="cv-isolation-probe-B"

mkdir -p "$CELL/run" "$CELL/verify"
"$ENGINE_BIN" --serve --bind 127.0.0.1 --port "$CV_PORT" \
  >"$CELL/run/engine.stdout" 2>"$CELL/run/engine.stderr" &
ENGINE_PID=$!

deadline=$((SECONDS + 120))
while (( SECONDS < deadline )); do
  curl -sf --max-time 2 "$BASE/ready" >/dev/null 2>&1 && break
  sleep 1
done
curl -sf --max-time 5 "$BASE/ready" >/dev/null || { echo "engine not ready"; exit 1; }

export CV_ENGINE_BASE="$BASE"
"$ROOT_DIR/scripts/bind_corpus.sh" "$CASE_ID" "$ARM"

echo "=== preflight_corpus_auth (authorization only; not a gold gate) ==="
"$ROOT_DIR/scripts/preflight_corpus_auth.sh" "$CASE_ID" "$ARM"

# --- Probe 1: gold-bearing retrieval under bound session ---
# Package-level harness confidence only. Scored cells must NOT require gold hits.
GOAL="$(cat "$CELL/goal.txt")"
GOAL_JSON="$(python3 - <<PY
import json
print(json.dumps({"goal": open("$CELL/goal.txt").read(), "session_id": "$SESSION_A"}))
PY
)"
echo "POST /v1/goals (bound session $SESSION_A)"
curl -sf --max-time 900 -X POST "$BASE/v1/goals" \
  -H 'Content-Type: application/json' \
  -d "$GOAL_JSON" | tee "$CELL/verify/goals_accept_A.json"

TRACE="$THOTH_WORKSPACE_PATH/decision_trace.jsonl"
deadline=$((SECONDS + 2700))
terminal=""
while (( SECONDS < deadline )); do
  if [[ -f "$TRACE" ]]; then
    hit="$(python3 - "$TRACE" <<'PY'
import json,sys
last=""
for line in open(sys.argv[1]):
  line=line.strip()
  if not line: continue
  try: o=json.loads(line)
  except Exception: continue
  t=o.get("event_type") or ""
  if t in ("PLAN_COMPLETED","PLAN_FAILED","PLAN_ABORTED"):
    last=t
print(last)
PY
)"
    if [[ -n "$hit" ]]; then
      sleep 3
      terminal="$hit"
      break
    fi
  fi
  sleep 2
done
[[ -n "$terminal" ]] || { echo "FAIL: no terminal for session A"; exit 2; }
echo "session A terminal=$terminal"

python3 - "$TRACE" "$CELL/verify/retrieval_A.json" <<'PY'
import json, sys
trace_path, out_path = sys.argv[1], sys.argv[2]
gold = ["915", "Helios", "carrier", "hop", "250", "DEV-W09", "FB-4481", "ALPHA-7",
        "Quorum", "witness", "6.14.0", "relay-west"]
retrieves = []
for line in open(trace_path):
    line=line.strip()
    if not line: continue
    o=json.loads(line)
    if o.get("event_type") != "STEP_COMPLETED":
        continue
    if "retrieve" not in (o.get("step_id") or ""):
        continue
    result = (o.get("metadata") or {}).get("result") or {}
    data = result.get("data") or {}
    chunks = data.get("chunks") or []
    scope = ((result.get("diagnostics") or {}).get("retrieval_trace") or {}).get("retrieval_scope") or {}
    texts = []
    for c in chunks:
        texts.append(c.get("content") or c.get("text") or "")
    blob = "\n".join(texts)
    hits = [g for g in gold if g.lower() in blob.lower()]
    retrieves.append({
        "step_id": o.get("step_id"),
        "n_chunks": len(chunks),
        "retrieved_chunk_count": result.get("retrieved_chunk_count"),
        "retrieval_empty": result.get("retrieval_empty"),
        "index_populated": result.get("index_populated"),
        "allowed_tiers": scope.get("allowed_tiers"),
        "selected_documents": scope.get("selected_documents"),
        "scope_type": scope.get("scope_type"),
        "gold_token_hits": hits,
        "chunk_previews": [t[:160] for t in texts[:5]],
    })
open(out_path,"w").write(json.dumps({"retrieves": retrieves}, indent=2)+"\n")
ok = any(r["n_chunks"] > 0 and r["gold_token_hits"] for r in retrieves)
print(json.dumps({"ok": ok, "n_retrieve_steps": len(retrieves), "first": retrieves[0] if retrieves else None}, indent=2))
sys.exit(0 if ok else 1)
PY
echo "PASS: gold-bearing retrieval under bound session"

# --- Probe 2: cross-session isolation (same workspace/engine, different session, no bind) ---
# Clear decision_trace marker by recording offset
OFFSET="$(wc -l < "$TRACE" | tr -d ' ')"
GOAL_JSON_B="$(python3 - <<PY
import json
print(json.dumps({"goal": open("$CELL/goal.txt").read(), "session_id": "$SESSION_B"}))
PY
)"
echo "POST /v1/goals (unbound session $SESSION_B)"
curl -sf --max-time 900 -X POST "$BASE/v1/goals" \
  -H 'Content-Type: application/json' \
  -d "$GOAL_JSON_B" | tee "$CELL/verify/goals_accept_B.json"

deadline=$((SECONDS + 2700))
terminal_b=""
while (( SECONDS < deadline )); do
  if [[ -f "$TRACE" ]]; then
    hit="$(python3 - "$TRACE" "$OFFSET" <<'PY'
import json,sys
path, skip = sys.argv[1], int(sys.argv[2])
last=""
with open(path) as f:
  for i,line in enumerate(f):
    if i < skip: continue
    line=line.strip()
    if not line: continue
    try: o=json.loads(line)
    except Exception: continue
    t=o.get("event_type") or ""
    if t in ("PLAN_COMPLETED","PLAN_FAILED","PLAN_ABORTED"):
      last=t
print(last)
PY
)"
    if [[ -n "$hit" ]]; then
      sleep 3
      terminal_b="$hit"
      break
    fi
  fi
  sleep 2
done
[[ -n "$terminal_b" ]] || { echo "FAIL: no terminal for session B"; exit 2; }
echo "session B terminal=$terminal_b"

python3 - "$TRACE" "$OFFSET" "$CELL/verify/retrieval_B.json" <<'PY'
import json, sys
trace_path, skip, out_path = sys.argv[1], int(sys.argv[2]), sys.argv[3]
retrieves=[]
with open(trace_path) as f:
  for i,line in enumerate(f):
    if i < skip: continue
    line=line.strip()
    if not line: continue
    o=json.loads(line)
    if o.get("event_type") != "STEP_COMPLETED":
        continue
    if "retrieve" not in (o.get("step_id") or ""):
        continue
    result=(o.get("metadata") or {}).get("result") or {}
    data=result.get("data") or {}
    chunks=data.get("chunks") or []
    scope=((result.get("diagnostics") or {}).get("retrieval_trace") or {}).get("retrieval_scope") or {}
    retrieves.append({
        "n_chunks": len(chunks),
        "retrieval_empty": result.get("retrieval_empty"),
        "selected_documents": scope.get("selected_documents"),
        "allowed_tiers": scope.get("allowed_tiers"),
        "active_context_key": scope.get("active_context_key"),
    })
open(out_path,"w").write(json.dumps({"retrieves": retrieves}, indent=2)+"\n")
# Isolation: no gold chunks for unbound session
ok = all(r["n_chunks"] == 0 for r in retrieves) and len(retrieves) >= 1
print(json.dumps({"ok": ok, "retrieves": retrieves}, indent=2))
sys.exit(0 if ok else 1)
PY
echo "PASS: cross-session isolation (unbound session empty retrieval)"

# Admission summary from bind list
python3 - "$CELL/bind/corpus_list.json" "$SESSION_A" <<'PY'
import json,sys
docs=(json.load(open(sys.argv[1])).get("documents") or [])
indexed=[d for d in docs if d.get("status")=="indexed"]
print(json.dumps({"indexed_documents": len(indexed), "names": [d.get("name") for d in indexed]}, indent=2))
if len(indexed) < 11:
    raise SystemExit("expected >=11 indexed corpus docs")
PY

cat >"$CELL/verify/SUMMARY.json" <<EOF
{
  "status": "pass",
  "cv_root": "$CV_ROOT",
  "bound_session": "$SESSION_A",
  "isolation_session": "$SESSION_B",
  "checks": ["session_bind_ingest", "gold_bearing_retrieval", "cross_session_isolation"]
}
EOF
echo "=== ALL ADMISSION CHECKS PASSED ==="
echo "Artifacts: $CELL/verify/"
