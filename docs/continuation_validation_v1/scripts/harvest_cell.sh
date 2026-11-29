#!/usr/bin/env bash
# Copy durable cell artifacts after a run. Does not submit goals or touch production.
# Usage: harvest_cell.sh <CV_ROOT> <CV-0N> <A|B>
set -euo pipefail

CV_ROOT="${1:?CV_ROOT}"
CASE_ID="${2:?case}"
ARM="${3:?arm}"
CELL="$CV_ROOT/cells/${CASE_ID}/${ARM}"
WS="$CELL/workspace"
LOGS="$CELL/logs"
OUT="$CELL/harvest"
mkdir -p "$OUT"

copy_if() {
  local src="$1" dst="$2"
  if [[ -f "$src" ]]; then
    cp -a "$src" "$dst"
    echo "copied $(basename "$src")"
  else
    echo "missing $src" >&2
  fi
}

copy_if "$WS/decision_trace.jsonl" "$OUT/decision_trace.jsonl"
copy_if "$WS/memory.db" "$OUT/memory.db"
copy_if "$WS/retrieval_config.json" "$OUT/retrieval_config.json"
copy_if "$LOGS/generation_calls.jsonl" "$OUT/generation_calls.jsonl"
# Structured / cognitive logs may live under logs depending on deploy
if [[ -d "$LOGS" ]]; then
  find "$LOGS" -maxdepth 2 -type f \( -name '*.jsonl' -o -name '*.log' \) \
    -exec cp -a {} "$OUT/" \;
fi

# Manifest of what this harvest can and cannot provide (spine as frozen).
cat > "$OUT/HARVEST_CAPABILITY.txt" <<'EOF'
Durable without extra instrumentation:
- decision_trace.jsonl — PLAN_CREATED, REFLECTION_REPLAN, PLANNER_CONTEXT_ASSEMBLY (byte metrics + goal), terminals
- memory.db — active/cognate plans, trajectories (working + scored), capture.evaluation (Stage 2), predecessor links
- generation_calls.jsonl — generation metadata/tokens/sha only (prompt/completion text intentionally forbidden)
- retrieval evidence — RETRIEVAL step results / included_evidence in episode or trajectory step payloads
- intermediate conclusions — included_intermediate_conclusions + delivery flags on LLM step results
- successor trajectories — traj-<successor_plan_id> rows after assessment handoff

NOT durable in current spine (no production change in this freeze):
- Full planner prompt text
- Full synthesis prompt text (live path stores prompt_chars only; mock path may embed synthesis_prompt)

If full prompt text is required before scoring, stop and request approved instrumentation; do not alter PROTOCOL.md.
EOF

(
  cd "$OUT"
  find . -type f | sort | while read -r f; do sha256sum "$f"; done
) > "$OUT/SHA256SUMS.txt"

echo "Harvest written to $OUT"
