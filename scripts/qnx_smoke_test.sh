#!/bin/sh
# qnx_smoke_test.sh - step-by-step check of InfusionGuard ON THE QNX 8.0 VM.
# Plain /bin/sh, only uses tools expected on the QNX image (sed, grep, pidin,
# slog2info). Run as root from the project folder and save the output:
#
#   sh scripts/qnx_smoke_test.sh 2>&1 | tee docs/qnx_session.log
#
# Optional first argument: binary folder (default build/qnx-native/bin, falls
# back to build/qnx/bin if you cross-compiled).

BIN=${1:-build/qnx-native/bin}
[ -x "$BIN/pumpsim" ] || BIN=build/qnx/bin
export IG_RUN_DIR=/tmp/infusionguard
FAILS=0
step() { echo; echo "===== STEP $1: $2 ====="; }
ok()   { echo "PASS: $*"; }
bad()  { echo "FAIL: $*"; FAILS=$((FAILS+1)); }
get()  { echo " $1" | sed -n "s/.* $2=\([^ ]*\).*/\1/p"; }   # value of key=... in a state line

step 1 "Are we on QNX?"
uname -a
date
case "$(uname -s)" in *QNX*) ok "running on QNX" ;; *) bad "uname does not say QNX (this script is meant for the QNX VM)";; esac
if [ "$(id -u 2>/dev/null)" = "0" ]; then ok "running as root"; else echo "WARNING: not root. /dev/pump0 needs root: run 'su' (password root) or use sudo."; fi
(gcc --version 2>/dev/null || clang --version 2>/dev/null || qcc -V 2>&1) | head -n 1

step 2 "Binaries"
if [ ! -x "$BIN/pumpsim" ]; then
  echo "No binaries yet, building natively with: make qnx-native"
  make qnx-native || { bad "build failed: copy the errors above to the builder"; exit 1; }
  BIN=build/qnx-native/bin
fi
ls -l "$BIN"
file "$BIN/pumpsim" 2>/dev/null

step 3 "Start all processes"
sh scripts/start_all.sh "$BIN" 120 50
sleep 2

step 4 "The resource manager /dev/pump0 (a device that is just a file)"
ls -l /dev/pump0 && ok "/dev/pump0 exists" || bad "/dev/pump0 missing (see $IG_RUN_DIR/logs/pumpsim.log)"
echo "\$ cat /dev/pump0"
cat /dev/pump0
echo "\$ ls /dev/name/local   (named channels from name_attach)"
ls /dev/name/local

step 5 "Separate processes and their states (pidin)"
pidin | grep -E "pumpsim|flowctl|safetyd|alarmd|auditd" || bad "pidin shows no InfusionGuard processes"
echo "Priorities (look for 60 safetyd, 50 pumpsim, 40 flowctl, 30 alarmd, 20 auditd):"
for p in pumpsim safetyd flowctl alarmd auditd; do pidin -p "$p" 2>/dev/null | sed -n '2,3p'; done

step 6 "Steady state"
S=$("$BIN/faultctl" state); echo "$S"
F=$(get "$S" flow)
case "$F" in 11[0-9].*|12[0-9].*) ok "flow $F mL/h near the 120 prescribed";; *) bad "flow is $F, expected about 120";; esac

for CASE in occlusion:OCCLUSION air:AIR_IN_LINE hang:HEARTBEAT_LOST stuck:IMPLAUSIBLE_FLOW; do
  FAULT=${CASE%%:*}; WANT=${CASE##*:}
  step 7 "Inject $FAULT, expect the supervisor to stop the pump ($WANT)"
  "$BIN/faultctl" "$FAULT"
  sleep 2
  S=$("$BIN/faultctl" state); echo "$S"
  if [ "$(get "$S" estop)" = 1 ] && [ "$(get "$S" reason)" = "$WANT" ]; then
    ok "$FAULT: pump stopped by safetyd, reason $WANT, fault to stop $(get "$S" fault_to_stop_ms) ms (in a VM)"
  else
    bad "$FAULT: estop=$(get "$S" estop) reason=$(get "$S" reason)"
  fi
  "$BIN/faultctl" status
  "$BIN/faultctl" reset
  sleep 1
  echo "after reset, before acknowledge: alarm=$(get "$("$BIN/faultctl" state)" alarm_state)  (expect LATCHED)"
  "$BIN/faultctl" ack
  sleep 2
done

step 8 "slog2 log (QNX system logger)"
slog2info -b infusionguard 2>/dev/null | tail -n 25 || echo "slog2info -b infusionguard gave nothing; try: slog2info | grep -i infusion"

step 9 "Stop everything and verify the tamper-evident audit log"
sh scripts/stop_all.sh
"$BIN/auditd" -V $IG_RUN_DIR/audit.jsonl && ok "audit chain intact" || bad "audit verify failed on the untouched log"
cp $IG_RUN_DIR/audit.jsonl /tmp/ig_tampered.jsonl
sed '5s/"msg":"./"msg":"X/' $IG_RUN_DIR/audit.jsonl > /tmp/ig_tampered.jsonl
if "$BIN/auditd" -V /tmp/ig_tampered.jsonl; then bad "tampering was NOT detected"; else ok "tampering detected"; fi
echo "Last 3 audit lines:"; tail -n 3 $IG_RUN_DIR/audit.jsonl

echo
if [ $FAILS -eq 0 ]; then echo "QNX SMOKE TEST PASSED"; else echo "QNX SMOKE TEST: $FAILS problem(s), see FAIL lines above"; fi
