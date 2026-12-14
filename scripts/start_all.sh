#!/bin/sh
# start_all.sh - start every InfusionGuard process in the right order.
# Works on QNX 8.0 and on Linux (plain /bin/sh, no bash needed).
#
#   scripts/start_all.sh [BIN_DIR] [RATE_mL_h] [VTBI_mL] [DASH_HOST_IP]
#
# BIN_DIR defaults to build/qnx-native/bin on QNX and build/linux/bin on Linux.
# If DASH_HOST_IP is given, ui_tcp streams to that host (port 7070).
# Logs go to $IG_RUN_DIR/logs (default /tmp/infusionguard/logs).
# Stop everything with: scripts/stop_all.sh

case "$(uname -s)" in
  *QNX*|*qnx*) DEFAULT_BIN=build/qnx-native/bin ;;
  *)           DEFAULT_BIN=build/linux/bin ;;
esac
BIN=${1:-$DEFAULT_BIN}
RATE=${2:-120}
VTBI=${3:-50}
DASH=${4:-}
RUN=${IG_RUN_DIR:-/tmp/infusionguard}
export IG_RUN_DIR="$RUN"

if [ ! -x "$BIN/pumpsim" ]; then
  echo "error: $BIN/pumpsim not found. Build first (make linux, make qnx-native or make qnx)."
  exit 1
fi

# Fresh run directory each time (the audit log starts a new chain).
if [ -d "$RUN" ]; then
  for f in "$RUN"/*.pid; do [ -f "$f" ] && kill "$(cat "$f")" 2>/dev/null; done
  sleep 0.3 2>/dev/null || sleep 1
fi
rm -rf "$RUN"
mkdir -p "$RUN/logs"

start() {  # name, args...
  name=$1; shift
  "$BIN/$name" "$@" >"$RUN/logs/$name.log" 2>&1 &
  echo "started $name (pid $!)"
}

start auditd            # 1. audit first, so every later event is recorded
sleep 1
start alarmd            # 2. alarm manager
start pumpsim           # 3. the pump (/dev/pump0 on QNX)
sleep 1
start safetyd -r "$RATE" -v "$VTBI"    # 4. supervisor BEFORE the controller
sleep 1
start flowctl -r "$RATE" -v "$VTBI"    # 5. controller starts pumping
if [ -n "$DASH" ]; then
  start ui_tcp -h "$DASH" -p 7070
fi
sleep 1
echo
echo "InfusionGuard running. Rate $RATE mL/h, VTBI $VTBI mL. Run dir $RUN"
echo "Try:  $BIN/faultctl status     $BIN/faultctl occlusion     $BIN/faultctl watch"
