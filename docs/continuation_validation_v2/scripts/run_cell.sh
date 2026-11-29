#!/usr/bin/env bash
# Run one CV v2 cell: prepare → serve → session-bind corpus → live goal → harvest.
# Does not touch production workspace. Full matrix execution requires separate approval.
set -euo pipefail

CASE_ID="${1:?case}"
ARM="${2:?arm}"
ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
CV_ROOT="${CV_ROOT:?set CV_ROOT}"
ENGINE_BIN="${ENGINE_BIN:?set ENGINE_BIN}"
CV_PORT="${CV_PORT:-8194}"
CELL_TIMEOUT_SEC="${CELL_TIMEOUT_SEC:-2700}"
PLAN_ACCEPT_TIMEOUT_SEC="${PLAN_ACCEPT_TIMEOUT_SEC:-900}"
BASE="http://127.0.0.1:${CV_PORT}"

"$ROOT_DIR/scripts/prepare_cell.sh" "$CASE_ID" "$ARM"
CELL="$CV_ROOT/cells/${CASE_ID}/${ARM}"
# shellcheck disable=SC1090
source "$CELL/env.sh"

export THOTH_INFERENCE_BASE_URL="${THOTH_INFERENCE_BASE_URL:-http://127.0.0.1:8082}"
export THOTH_EMBED_BASE_URL="${THOTH_EMBED_BASE_URL:-http://127.0.0.1:8081}"
export THOTH_INFERENCE_BACKEND=llama_cpp
mkdir -p "$CELL/run"

echo "[run_cell] start engine on ${BASE}"
"$ENGINE_BIN" --serve --bind 127.0.0.1 --port "$CV_PORT" \
  >"$CELL/run/engine.stdout" 2>"$CELL/run/engine.stderr" &
ENGINE_PID=$!
cleanup() {
  if kill -0 "$ENGINE_PID" 2>/dev/null; then
    kill -TERM "$ENGINE_PID" 2>/dev/null || true
    for _ in 1 2 3 4 5 6 7 8 9 10; do
      kill -0 "$ENGINE_PID" 2>/dev/null || break
      sleep 1
    done
    kill -KILL "$ENGINE_PID" 2>/dev/null || true
    wait "$ENGINE_PID" 2>/dev/null || true
  fi
}
trap cleanup EXIT

deadline=$((SECONDS + 120))
while (( SECONDS < deadline )); do
  curl -sf --max-time 2 "$BASE/ready" >/dev/null 2>&1 && break
  sleep 1
done
curl -sf --max-time 5 "$BASE/ready" | tee "$CELL/run/ready.json" >/dev/null

echo "[run_cell] bind corpus to session $CV_SESSION_ID"
export CV_ENGINE_BASE="$BASE"
"$ROOT_DIR/scripts/bind_corpus.sh" "$CASE_ID" "$ARM"

echo "[run_cell] corpus authorization preflight (no gold gate)"
"$ROOT_DIR/scripts/preflight_corpus_auth.sh" "$CASE_ID" "$ARM"

{
  echo "engine_bin=$ENGINE_BIN"
  echo "case=$CASE_ID arm=$ARM session=$CV_SESSION_ID"
  echo "THOTH_WORKSPACE_PATH=$THOTH_WORKSPACE_PATH"
  echo "auth=session_bound_POST_/v1/rag/documents"
  echo "preflight=corpus_authorization_only"
  date -Is
} | tee "$CELL/run/identity.txt" >/dev/null

START_EPOCH=$(date +%s)
printf '%s\n' "$START_EPOCH" >"$CELL/run/start_epoch.txt"

GOAL_JSON=$(python3 - <<PY
import json
print(json.dumps({"goal": open("$CELL/goal.txt").read(), "session_id": "$CV_SESSION_ID"}))
PY
)

echo "[run_cell] POST /v1/goals"
curl -sf --max-time "$PLAN_ACCEPT_TIMEOUT_SEC" -X POST "$BASE/v1/goals" \
  -H 'Content-Type: application/json' \
  -d "$GOAL_JSON" | tee "$CELL/run/goals_accept.json"

TRACE="$THOTH_WORKSPACE_PATH/decision_trace.jsonl"
deadline=$((SECONDS + CELL_TIMEOUT_SEC))
terminal=""
while (( SECONDS < deadline )); do
  if [[ -f "$TRACE" ]]; then
    hit=$(python3 - "$TRACE" <<'PY'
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
)
    if [[ -n "$hit" ]]; then
      sleep 8
      terminal="$hit"
      break
    fi
  fi
  sleep 2
done

END_EPOCH=$(date +%s)
printf '%s\n' "$END_EPOCH" >"$CELL/run/end_epoch.txt"
printf '%s\n' "$((END_EPOCH - START_EPOCH))" >"$CELL/run/elapsed_sec.txt"
printf '%s\n' "${terminal:-TIMEOUT}" >"$CELL/run/terminal.txt"

[[ -n "$terminal" ]] || { echo "FAIL: timeout"; "$ROOT_DIR/scripts/harvest_cell.sh" "$CV_ROOT" "$CASE_ID" "$ARM" || true; exit 2; }

"$ROOT_DIR/scripts/harvest_cell.sh" "$CV_ROOT" "$CASE_ID" "$ARM"
echo "[run_cell] done $CASE_ID/$ARM terminal=$terminal"
