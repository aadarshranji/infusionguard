# Notes for the writer: InfusionGuard

Audience: Aadarsh (mech eng student, beginner coder). Write plain English, no em dashes.

## What it is (2 sentences)
A simulated infusion pump on QNX 8.0 where a separate "safety supervisor" program watches the pump and the controller and stops the motor by itself when something goes wrong (blocked line, air bubble, frozen controller, stuck sensor). Every event goes into an alarm system that stays on until a person acknowledges it, and into a log that detects if anyone edits it afterwards.

## Why judges should care
- QNX's selling points are separate processes, message passing, strict priorities and drivers as files. This project uses all of them for a reason, not for show: the supervisor is a separate process (priority 60) with its own channel and its own handle on the pump, so it still works when the controller (priority 40) freezes.
- The pump is a real QNX resource manager: `cat /dev/pump0` works. Faults are injected live, the stop time is measured and logged.
- Medical devices are a named QNX market. The tamper-evident audit log (SHA-256 hash chain) is an extra that most entries will not have.
- It is different from BrakeLab: the story is an independent safety channel, alarm management and an audit trail, not comparing control strategies.

## Prize targets
- Category: **Robotics & Medical** (pick this one only). Aim: Best in category or Runner-up. Also eligible for Grand Prize and Honorable Mention.
- Not aiming at a bonus prize (BrakeLab targets "Best use of QNX-specific Technologies", the codelab targets "Best Codelab").

## Every command in order (with expected result and time)
Linux part (optional, already done by the builder, 2 min): `make test` prints ALL TESTS PASSED.
QNX part, from docs/RUN_ON_QNX.md:
1. Start VM: `source ~/qnx800/qnxsdp-env.sh`, `cd` to the qemu folder, `mkqnximage --run`. (5 min if already installed)
2. `VM_IP=$(mkqnximage --getip)` prints 192.168.122.x. (1 min)
3. `scp -r infusionguard qnxuser@$VM_IP:/data/home/qnxuser/` password qnxuser. (1 min)
4. `ssh qnxuser@$VM_IP`, then `su` (password root). Prompt ends in #. (1 min)
5. `cd /data/home/qnxuser/infusionguard`, `uname -a` shows QNX 8.0, `which gcc clang cc make`. (1 min)
6. `make qnx-native` (or `make qnx-native CC=clang`): ends with "built in build/qnx-native/bin". (2 min, longer if errors: send errors to the builder)
7. `sh scripts/qnx_smoke_test.sh 2>&1 | tee docs/qnx_session.log`: ends with "QNX SMOKE TEST PASSED". (2 min)
8. Copy the log back with scp and commit it. (2 min)
9. Dashboard: host `python3 host/dash_server.py`, browser http://localhost:8080, VM `sh scripts/run_demo.sh build/qnx-native/bin 192.168.122.1`. (5 min)
10. Record the video using the shot list in README.md. (45 to 60 min including retakes)
11. Fill the VM reaction times into docs/EVIDENCE.md section 4 and README if wanted. (10 min)
12. Push to a public GitHub repo, check the MIT licence shows in the About box. (10 min)
13. Devpost form. (20 min)
Total after the VM works: about 2 to 3 hours.

## Tested vs untested (be honest in the guide)
- TESTED on Linux: 202 unit tests; the full 6-process system with all six faults stopping the pump within deadlines; latching alarms; audit verify and tamper detection; dashboard endpoints and fault buttons.
- Linux reaction times (5 runs, means): air 15 ms, slip 98 ms, stuck sensor 102 ms, hang 191 ms, runaway 199 ms, occlusion 807 ms (occlusion is slow because the simulated pressure takes about 0.76 s to build up).
- NOT TESTED: nothing has been compiled or run on QNX. The QNX code was written from the docs and only syntax-checked against hand-written stand-in headers. First QNX build may have small compile errors; that is expected.
- Unverified details: `_IO_INPUT_PAYLOAD` macro name (fallback documented), whether `-lslog2` links with native gcc, whether `/pps` exists on the image (optional feature, skipped if missing), `pidin -p name` output format, `sleep 0.3` in the start script on QNX (fallback built in).

## What Aadarsh must do himself
1. Get the QNX VM running (biggest risk; see the official codelabs linked in RUN_ON_QNX.md). Ask in the QNX Discord if stuck for more than a few hours.
2. Build and run on the VM (steps above), capture docs/qnx_session.log. Never fake or edit that file.
3. Send any compile errors back to the builder agent as pasted text.
4. Record the video (under 3 minutes, QNX terminal visible in the first 20 seconds, no music), upload public to YouTube.
5. Create a public GitHub repo (new repo, made during the hackathon), push this folder.
6. Devpost form.

## Suggested Devpost fields
- Title: InfusionGuard: an independent safety supervisor for an infusion pump on QNX
- Tagline: When the controller freezes, a separate higher-priority QNX process still stops the pump, raises a latching alarm and writes a tamper-evident record.
- Category: Robotics & Medical
- Built with: QNX 8.0, QNX Everywhere, C, resource manager, message passing, pulses, slog2, QEMU, Python, JavaScript
- Description: use README sections "The idea in one minute", "Architecture", "Fault demo", "Evidence of QNX use" (with VM numbers once captured), "How this was built (AI-assisted)" and the disclaimer line.
- Build instructions field: "QNX 8.0, x86_64 QEMU quick start image, native gcc on the VM (make qnx-native) or qcc -Vgcc_ntox86_64 (make qnx). Full steps in docs/RUN_ON_QNX.md."
- Must say somewhere: teaching simulation, not a medical device, not certified.

## Risks
- QNX code not yet compiled: budget one fix loop with the builder.
- Judges may see BrakeLab and InfusionGuard as similar (both have a supervisor). Keep the pitch on alarms, audit log, independent channel and the medical domain. Do not reuse BrakeLab text or video footage.
- Timing numbers in the VM will be noisier than Linux; always say "measured in a VM".
- Never claim medical certification or real-time guarantees.

## Key files to point the reader at
README.md, docs/RUN_ON_QNX.md, docs/EVIDENCE.md, docs/DISCLAIMER.md, scripts/qnx_smoke_test.sh, src/qnx/safetyd.c, src/qnx/pumpsim_resmgr.c, host/dashboard.html.
