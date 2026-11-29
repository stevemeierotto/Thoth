#!/usr/bin/env bash
# Copy durable cell artifacts after a run. Does not submit goals or touch production.
# Preserves complete databases (WAL-checkpointed), prompts, and execution records.
# Usage: harvest_cell.sh <CV_ROOT> <CV-0N> <A|B>
set -euo pipefail

CV_ROOT="${1:?CV_ROOT}"
CASE_ID="${2:?case}"
ARM="${3:?arm}"
CELL="$CV_ROOT/cells/${CASE_ID}/${ARM}"
WS="$CELL/workspace"
LOGS="$CELL/logs"
OUT="$CELL/harvest"
mkdir -p "$OUT" "$OUT/run" "$OUT/bind" "$OUT/preflight"

copy_if() {
  local src="$1" dst="$2"
  if [[ -f "$src" ]]; then
    mkdir -p "$(dirname "$dst")"
    cp -a "$src" "$dst"
    echo "copied $(basename "$src")"
  else
    echo "missing $src" >&2
  fi
}

copy_dir_files() {
  local src="$1" dst="$2"
  if [[ -d "$src" ]]; then
    mkdir -p "$dst"
    find "$src" -maxdepth 1 -type f -exec cp -a {} "$dst/" \;
    echo "copied dir $(basename "$src") -> $(basename "$dst")"
  fi
}

# --- Core execution / memory ---
copy_if "$WS/decision_trace.jsonl" "$OUT/decision_trace.jsonl"

# SQLite may be in WAL mode — checkpoint + VACUUM INTO so harvest is self-contained.
if [[ -f "$WS/memory.db" ]]; then
  python3 - "$WS/memory.db" "$OUT/memory.db" <<'PY' || copy_if "$WS/memory.db" "$OUT/memory.db"
import sqlite3, sys
from pathlib import Path
src, dst = Path(sys.argv[1]), Path(sys.argv[2])
con = sqlite3.connect(str(src))
con.execute("PRAGMA wal_checkpoint(FULL)")
tmp = dst.with_suffix(".db.tmp")
if tmp.exists():
    tmp.unlink()
con.execute(f"VACUUM INTO '{tmp}'")
con.close()
tmp.replace(dst)
print("copied memory.db (wal-checkpointed)")
PY
else
  echo "missing $WS/memory.db" >&2
fi

copy_if "$WS/retrieval_config.json" "$OUT/retrieval_config.json"
copy_if "$WS/chat_sessions.json" "$OUT/chat_sessions.json"
copy_if "$WS/rag_attachment_registry.json" "$OUT/rag_attachment_registry.json"
# Vector index is large; record presence + size rather than mandatory full copy.
if [[ -f "$WS/rag_index.bin" ]]; then
  stat -c '%n %s' "$WS/rag_index.bin" >"$OUT/rag_index.bin.stat" 2>/dev/null \
    || stat -f '%N %z' "$WS/rag_index.bin" >"$OUT/rag_index.bin.stat"
  echo "recorded rag_index.bin.stat"
else
  echo "missing $WS/rag_index.bin" >&2
fi

# --- Prompt / generation logs ---
copy_if "$LOGS/generation_calls.jsonl" "$OUT/generation_calls.jsonl"
copy_if "$LOGS/experimental_prompts.jsonl" "$OUT/experimental_prompts.jsonl"
if [[ -d "$LOGS" ]]; then
  find "$LOGS" -maxdepth 2 -type f \( -name '*.jsonl' -o -name '*.log' \) \
    -exec cp -a {} "$OUT/" \;
fi

# --- Authorization + run records ---
copy_dir_files "$CELL/bind" "$OUT/bind"
copy_dir_files "$CELL/preflight" "$OUT/preflight"
copy_dir_files "$CELL/run" "$OUT/run"
copy_if "$CELL/goal.txt" "$OUT/goal.txt"
copy_if "$CELL/session_id.txt" "$OUT/session_id.txt"
copy_if "$CELL/env.sh" "$OUT/env.sh"

# Manifest of what this harvest can and cannot provide (spine as frozen).
cat > "$OUT/HARVEST_CAPABILITY.txt" <<'EOF'
Durable without extra instrumentation:
- decision_trace.jsonl — PLAN_CREATED, REFLECTION_REPLAN, PLANNER_CONTEXT_ASSEMBLY (byte metrics + goal), terminals
- memory.db — active/cognate plans, trajectories (working + scored), capture.evaluation (Stage 2), predecessor links
  (harvest uses PRAGMA wal_checkpoint(FULL) + VACUUM INTO for a complete self-contained DB)
- generation_calls.jsonl — generation metadata/tokens/sha only (prompt/completion text intentionally forbidden)
- retrieval evidence — RETRIEVAL step results / included_evidence in episode or trajectory step payloads
- intermediate conclusions — included_intermediate_conclusions + delivery flags on LLM step results
- successor trajectories — traj-<successor_plan_id> rows after assessment handoff
- rag_attachment_registry.json — session ownership of corpus files (authorization evidence)
- bind/ + preflight/ — session-bound ingest log, corpus list, authorization SUMMARY
- run/ — identity, goals accept, terminal, timing, engine stdout/stderr

With THOTH_EXPERIMENTAL_PROMPT_CAPTURE=1 (CV cell env; default OFF in production):
- experimental_prompts.jsonl — actual submitted prompt text at LLMInterface::generateCall for
  plan / plan_retry / revision / revision_retry / synthesis / experience_eval, with generation_id,
  plan_id, session_id, task_id, prompt_sha256. Not written to memory.db.

rag_index.bin: size recorded in rag_index.bin.stat (full binary optional for archive).

See docs/continuation_validation_v1/INSTRUMENTATION.md (delta vs frozen engine dd5d6b5;
runtime engine for CV cells: 8f9fe5a prompt-capture amendment).
EOF

(
  cd "$OUT"
  find . -type f | sort | while read -r f; do sha256sum "$f"; done
) > "$OUT/SHA256SUMS.txt"

# Completeness gate: core artifacts must exist for a successful harvest claim.
missing=0
for req in decision_trace.jsonl memory.db; do
  if [[ ! -f "$OUT/$req" ]]; then
    echo "HARVEST INCOMPLETE: missing $req" >&2
    missing=1
  fi
done
# Prompts: required when capture was enabled (CV cells always set it).
if [[ ! -f "$OUT/experimental_prompts.jsonl" ]]; then
  echo "HARVEST WARN: experimental_prompts.jsonl absent (expected when capture=1)" >&2
fi
if [[ ! -f "$OUT/rag_attachment_registry.json" ]]; then
  echo "HARVEST WARN: rag_attachment_registry.json absent" >&2
fi

[[ "$missing" -eq 0 ]] || exit 1
echo "Harvest written to $OUT"
