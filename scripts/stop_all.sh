#!/bin/sh
# stop_all.sh - stop every InfusionGuard process started by start_all.sh.
RUN=${IG_RUN_DIR:-/tmp/infusionguard}
for f in "$RUN"/*.pid; do
  [ -f "$f" ] || continue
  pid=$(cat "$f")
  kill -CONT "$pid" 2>/dev/null   # in case flowctl was frozen
  kill "$pid" 2>/dev/null && echo "stopped $(basename "$f" .pid) ($pid)"
  rm -f "$f"
done
