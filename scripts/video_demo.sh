#!/bin/sh
# video_demo.sh - narrated demo for the hackathon video. Runs ON the QNX 8.0 target.
cd "$(dirname "$0")/.." || exit 1
banner() { echo; echo "================================================================"; echo "  $*"; echo "================================================================"; }
run() { echo; echo "$ $*"; sh -c "$*"; }
clear
banner "InfusionGuard: an independent safety supervisor"
echo "  Teaching simulation of an infusion pump. Not a medical device."
echo "  Running live on QNX 8.0 (QNX OS in a VirtualBox VM, built with qcc)"
run "uname -a"
run "pidin info | head -3"
sleep 4
PAUSE=2 sh scripts/run_demo.sh build/qnx/bin
sh scripts/stop_all.sh >/dev/null 2>&1
banner "QNX system log (slog2info), last lines from our processes"
slog2info 2>/dev/null | tail -8
banner "Done. Source, build steps and evidence log in the GitHub repo."
sleep 5
