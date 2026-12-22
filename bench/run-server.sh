#!/usr/bin/env bash
# bench/run-server.sh — cstar's http_app against Node.js's http module in three scenarios (Phase 19).
# The runner is bench/server/run.py (builds hello.cst and bench/tools/httpload.c into bench/bin/, checks
# that both servers send the expected bytes, then times them pinned to one core each). It only prints;
# copy the tables into docs/performance/vs-node.md by hand to record a run.
# Usage: bash bench/run-server.sh [ROUNDS]     (default 5; needs build/cstar, clang, node, python3)
set -euo pipefail
cd "$(dirname "$0")/.."
exec python3 bench/server/run.py "$@"
