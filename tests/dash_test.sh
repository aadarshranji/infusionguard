#!/usr/bin/env bash
# dash_test.sh - start the system, the host dashboard server and ui_tcp,
# then check every HTTP endpoint with curl, including a fault command
# sent from the dashboard back to the target.
set -u
cd "$(dirname "$0")/.."
B=build/linux/bin
export IG_RUN_DIR=$(mktemp -d /tmp/ig_dash.XXXXXX)
FEED=17070; HTTP=18080; FAILS=0
pass() { echo "  PASS  $*"; }
fail() { echo "  FAIL  $*"; FAILS=$((FAILS+1)); }
cleanup() { sh scripts/stop_all.sh >/dev/null 2>&1; kill "$DASH_PID" 2>/dev/null; rm -rf "$IG_RUN_DIR"; }
trap cleanup EXIT

python3 host/dash_server.py --bind 127.0.0.1 --feed-port $FEED --http-port $HTTP >"$IG_RUN_DIR/dash.log" 2>&1 &
DASH_PID=$!
sh scripts/start_all.sh "$B" 120 50 >/dev/null
$B/ui_tcp -h 127.0.0.1 -p $FEED >"$IG_RUN_DIR/logs/ui_tcp.log" 2>&1 &
echo $! > "$IG_RUN_DIR/ui_tcp.pid"
sleep 3

U=http://127.0.0.1:$HTTP
curl -sf $U/ | grep -q "InfusionGuard dashboard" && pass "GET / serves dashboard.html" || fail "GET /"
S=$(curl -sf $U/api/state)
echo "$S" | python3 -c 'import json,sys; s=json.load(sys.stdin); assert s["connected"] and s["pump"]["ok"]==1 and 100<s["pump"]["flow_meas"]<140, s' \
  && pass "GET /api/state: connected, flow near 120 mL/h" || fail "GET /api/state: $S"
curl -sf $U/api/history | python3 -c 'import json,sys; h=json.load(sys.stdin); assert len(h)>=5 and "pressure" in h[0]' \
  && pass "GET /api/history returns samples" || fail "GET /api/history"
curl -sf $U/api/audit | python3 -c 'import json,sys; a=json.load(sys.stdin); assert any(x["type"]=="ARMED" for x in a) and all(len(x["hash"])==64 for x in a)' \
  && pass "GET /api/audit returns hash-chained lines" || fail "GET /api/audit"
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST -d '{"cmd":"rm -rf"}' $U/api/cmd)
[ "$code" = 400 ] && pass "POST /api/cmd rejects unknown command" || fail "unknown cmd gave $code"
curl -sf -X POST -H 'Content-Type: application/json' -d '{"cmd":"air"}' $U/api/cmd | grep -q '"sent": true' \
  && pass "POST /api/cmd air accepted" || fail "POST /api/cmd air"
sleep 1.5
curl -sf $U/api/state | python3 -c 'import json,sys; s=json.load(sys.stdin); assert s["pump"]["estop"]==1 and s["alarm"]["top"]=="AIR_IN_LINE", s' \
  && pass "dashboard command reached the target: pump stopped, AIR_IN_LINE alarm" || fail "fault from dashboard had no effect"
curl -sf $U/nope -o /dev/null; [ $? -ne 0 ] && pass "unknown path gives 404" || fail "404 check"

if [ $FAILS -eq 0 ]; then echo "DASHBOARD TEST PASSED"; exit 0; fi
echo "DASHBOARD TEST FAILED ($FAILS)"; exit 1
