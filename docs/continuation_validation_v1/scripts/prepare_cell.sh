#!/usr/bin/env bash
# Prepare one disposable cell for Continuation Validation v1.
# Does NOT start inference, submit goals, or touch production agent_workspace.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
CASE_ID="${1:-}"
ARM="${2:-}"
CV_ROOT="${CV_ROOT:-/tmp/thoth-cv-v1}"

usage() {
  echo "Usage: CV_ROOT=/tmp/thoth-cv-v1 $0 <CV-01|...|CV-06> <A|B>" >&2
  exit 2
}

[[ -n "$CASE_ID" && -n "$ARM" ]] || usage
case "$ARM" in A|B) ;; *) usage ;; esac
CASE_FILE="$ROOT_DIR/cases/${CASE_ID}.md"
[[ -f "$CASE_FILE" ]] || { echo "Missing case card: $CASE_FILE" >&2; exit 1; }

CELL="$CV_ROOT/cells/${CASE_ID}/${ARM}"
WS="$CELL/workspace"
LOGS="$CELL/logs"
mkdir -p "$WS/rag" "$LOGS"

# Fresh cell workspace (never production).
rm -f "$WS/memory.db" "$WS/rag_index.bin" "$WS/chat_sessions.json" 2>/dev/null || true
rm -rf "$WS/rag"
mkdir -p "$WS/rag"
cp -a "$ROOT_DIR/corpus/." "$WS/rag/"

# Goal text extracted from case card (## Goal section body until next ##).
GOAL_FILE="$CELL/goal.txt"
awk '
  /^## Goal$/ {grab=1; next}
  /^## / {if (grab) exit}
  grab {print}
' "$CASE_FILE" | sed '/./,$!d' | sed -e :a -e '/^\n*$/{$d;N;ba' -e '}' > "$GOAL_FILE"

# G1e retrieval weights if present in repo experiment seed; else skip.
SEED_RETRIEVAL="$ROOT_DIR/../../docker/experiment/retrieval_config.json"
if [[ -f "$SEED_RETRIEVAL" ]]; then
  cp -a "$SEED_RETRIEVAL" "$WS/retrieval_config.json"
  chmod 444 "$WS/retrieval_config.json" || true
fi

ENV_FILE="$CELL/env.sh"
{
  echo "export THOTH_WORKSPACE_PATH=\"$WS\""
  echo "export THOTH_LOGS_PATH=\"$LOGS\""
  echo "export THOTH_INFERENCE_BACKEND=llama_cpp"
  echo "export THOTH_INFERENCE_BASE_URL=\"\${THOTH_INFERENCE_BASE_URL:-http://127.0.0.1:8082}\""
  echo "export THOTH_EMBED_BASE_URL=\"\${THOTH_EMBED_BASE_URL:-http://127.0.0.1:8081}\""
  echo "export THOTH_INFERENCE_SEED=17001"
  echo "export THOTH_MAX_REFLECTIONS=2"
  # Opt-in experimental prompt capture (default off in production). Writes
  # \$THOTH_LOGS_PATH/experimental_prompts.jsonl only — not memory.db.
  echo "export THOTH_EXPERIMENTAL_PROMPT_CAPTURE=1"
  if [[ "$ARM" == "B" ]]; then
    echo "export THOTH_ASSESSMENT_GUIDED_CONTINUATION=1"
  else
    echo "unset THOTH_ASSESSMENT_GUIDED_CONTINUATION"
  fi
  echo "# Source this file, then run thoth-engine/GUI against this workspace only."
  echo "# Goal file: $GOAL_FILE"
} > "$ENV_FILE"

echo "Prepared cell: $CELL"
echo "  workspace=$WS"
echo "  logs=$LOGS"
echo "  goal=$GOAL_FILE"
echo "  env=$ENV_FILE"
echo "Corpus files: $(find "$WS/rag" -type f | wc -l)"
echo "NOTE: Does not execute the experiment. Index RAG and submit the goal only after freeze + approval."
