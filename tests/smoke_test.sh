#!/usr/bin/env bash
# smoke_test.sh - multi-process system test on Linux (the stand-in build).
# Starts all processes, injects faults, checks that the independent supervisor
# stops the pump within a deadline with the right reason, that high-priority
# alarms latch until acknowledged, and that the audit chain verifies, then
# fails after tampering.
#   REPEAT=5 bash tests/smoke_test.sh   -> run each fault 5 times, print min/max
set -u
cd "$(dirname "$0")/.."
B=build/linux/bin
export IG_RUN_DIR=$(mktemp -d /tmp/ig_smoke.XXXXXX)
REPEAT=${REPEAT:-1}
RESULTS=build/smoke_results.txt
FAILS=0
mkdir -p build; : > "$RESULTS"

pass() { echo "  PASS  $*"; }
fail() { echo "  FAIL  $*"; FAILS=$((FAILS+1)); }
field() { echo "$1" | tr ' ' '\n' | sed -n "s/^$2=//p"; }

cleanup() { sh scripts/stop_all.sh >/dev/null 2>&1; }
trap cleanup EXIT

sh scripts/start_all.sh "$B" 120 50 >/dev/null || { echo "start failed"; exit 1; }

wait_running() {   # wait until the pump runs normally again
  for _ in $(seq 1 40); do
    s=$($B/faultctl state)
    if [ "$(field "$s" estop)" = 0 ] && [ "$(field "$s" tripped)" = 0 ] && \
       awk -v f="$(field "$s" flow)" 'BEGIN{exit !(f>110 && f<130)}'; then return 0; fi
    sleep 0.1
  done
  return 1
}

if wait_running; then pass "system up, flow near 120 mL/h"; else fail "system did not reach steady flow"; $B/faultctl status; fi

# fault  expected-reason  deadline-ms (fault injection -> motor stopped)
CASES="occlusion:OCCLUSION:2000 air:AIR_IN_LINE:100 hang:HEARTBEAT_LOST:400 stuck:IMPLAUSIBLE_FLOW:300 runaway:OVER_INFUSION:500 slip:IMPLAUSIBLE_FLOW:300"
for rep in $(seq 1 "$REPEAT"); do
for c in $CASES; do
  IFS=: read -r fault reason deadline <<<"$c"
  $B/faultctl "$fault" >/dev/null
  ok=0
  for _ in $(seq 1 $(( deadline / 50 + 20 ))); do
    s=$($B/faultctl state)
    if [ "$(field "$s" estop)" = 1 ] && [ "$(field "$s" tripped)" = 1 ]; then ok=1; break; fi
    sleep 0.05
  done
  got=$(field "$s" reason); ms=$(field "$s" fault_to_stop_ms)
  if [ $ok = 1 ] && [ "$got" = "$reason" ] && awk -v m="$ms" -v d="$deadline" 'BEGIN{exit !(m>=0 && m<=d)}'; then
    pass "$fault -> $got, stopped $ms ms after injection (deadline $deadline ms)"
    echo "$fault $reason $ms $deadline" >> "$RESULTS"
  else
    fail "$fault: tripped=$ok reason=$got fault_to_stop_ms=$ms (want $reason within $deadline ms)"
  fi
  # motor must really be stopped
  [ "$(field "$s" motor)" = "0.0" ] || fail "$fault: motor still turning ($(field "$s" motor))"

  $B/faultctl reset >/dev/null
  sleep 0.2
  s=$($B/faultctl state)
  if [ "$rep" = 1 ]; then
    if [ "$(field "$s" alarm_state)" = LATCHED ] && [ "$(field "$s" sounding)" = 1 ]; then
      pass "$fault: alarm stays LATCHED after the cause is cleared"
    else
      fail "$fault: expected latched alarm, got $(field "$s" alarm)/$(field "$s" alarm_state)"
    fi
  fi
  $B/faultctl ack >/dev/null
  sleep 0.2
  [ "$(field "$($B/faultctl state)" alarm)" = NONE ] || fail "$fault: alarm not cleared by ack"
  wait_running || fail "$fault: pump did not resume after reset"
done
done

# Audit log: intact, then tampered
sh scripts/stop_all.sh >/dev/null 2>&1
LOG=$IG_RUN_DIR/audit.jsonl
out=$($B/auditd -V "$LOG"); rc=$?
if [ $rc = 0 ]; then pass "audit verify: $out"; else fail "audit verify on untouched log: $out"; fi
n_estop=$(grep -c '"type":"ESTOP"' "$LOG")
[ "$n_estop" -ge 6 ] && pass "audit log holds $n_estop ESTOP events" || fail "only $n_estop ESTOP events in audit log"

cp "$LOG" "$IG_RUN_DIR/t1.jsonl"
sed -i '5s/"msg":"./"msg":"X/' "$IG_RUN_DIR/t1.jsonl"
out=$($B/auditd -V "$IG_RUN_DIR/t1.jsonl"); rc=$?
if [ $rc = 1 ] && echo "$out" | grep -q "line=5"; then pass "edited line detected: $out"; else fail "edit not detected: $out"; fi

cp "$LOG" "$IG_RUN_DIR/t2.jsonl"
sed -i '7d' "$IG_RUN_DIR/t2.jsonl"
out=$($B/auditd -V "$IG_RUN_DIR/t2.jsonl"); rc=$?
if [ $rc = 1 ] && echo "$out" | grep -q "line=7"; then pass "deleted line detected: $out"; else fail "deletion not detected: $out"; fi

if [ "$REPEAT" -gt 1 ]; then
  echo "Reaction times over $REPEAT runs (ms, fault injected -> motor stopped, Linux stand-in):"
  awk '{k=$1" "$2; n[k]++; s[k]+=$3; if(!(k in mn)||$3<mn[k])mn[k]=$3; if($3>mx[k])mx[k]=$3}
       END{for(k in n) printf "  %-30s min %7.1f  mean %7.1f  max %7.1f\n", k, mn[k], s[k]/n[k], mx[k]}' "$RESULTS"
fi

rm -rf "$IG_RUN_DIR"
if [ $FAILS -eq 0 ]; then echo "SMOKE TEST PASSED"; exit 0; fi
echo "SMOKE TEST FAILED ($FAILS problems)"; exit 1
