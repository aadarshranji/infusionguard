#!/bin/sh
# run_demo.sh - narrated fault-injection demo for the video. Works on QNX and Linux.
#   sh scripts/run_demo.sh [BIN_DIR] [DASH_HOST_IP]
# With DASH_HOST_IP, ui_tcp streams to host/dash_server.py on that PC so the
# browser dashboard shows the same events.
case "$(uname -s)" in *QNX*|*qnx*) D=build/qnx-native/bin ;; *) D=build/linux/bin ;; esac
BIN=${1:-$D}
[ -x "$BIN/pumpsim" ] || BIN=build/qnx/bin
DASH=${2:-}
PAUSE=${PAUSE:-3}

say() { echo; echo "############################################################"; echo "# $*"; echo "############################################################"; }

say "InfusionGuard: an independent safety supervisor on $(uname -s). Teaching simulation, not a medical device."
sh scripts/start_all.sh "$BIN" 120 50 "$DASH"
sleep "$PAUSE"
"$BIN/faultctl" status
sleep "$PAUSE"

for f in occlusion air hang stuck; do
  case $f in
    occlusion) say "Fault: downstream occlusion. Pressure climbs; safetyd stops the motor after 2 ticks over 300 mmHg." ;;
    air)       say "Fault: air bubble at the detector. One 20 ms tick is enough." ;;
    hang)      say "Fault: the controller process is frozen (SIGSTOP). No heartbeat for 200 ms, safetyd stops the pump on its own channel." ;;
    stuck)     say "Fault: the flow sensor freezes. The plausibility rule notices the value stopped changing." ;;
  esac
  "$BIN/faultctl" $f
  sleep 2
  "$BIN/faultctl" status
  sleep "$PAUSE"
  say "Operator resets. The alarm stays LATCHED until someone acknowledges it."
  "$BIN/faultctl" reset
  sleep 1
  "$BIN/faultctl" status
  sleep "$PAUSE"
  "$BIN/faultctl" ack
  sleep 2
done

say "Every event is in a hash-chained audit log. Verify it, then tamper with one line."
RUN=${IG_RUN_DIR:-/tmp/infusionguard}
"$BIN/auditd" -V "$RUN/audit.jsonl"
sed '5s/"msg":"./"msg":"X/' "$RUN/audit.jsonl" > /tmp/ig_tampered.jsonl
"$BIN/auditd" -V /tmp/ig_tampered.jsonl
say "Done. Stop with: sh scripts/stop_all.sh"
