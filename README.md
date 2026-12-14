# InfusionGuard

**An infusion pump simulation where safety is part of the architecture: an independent supervisor process on QNX 8.0 that stops the pump on its own channel, a latching alarm manager, and a tamper-evident audit log.**

> Teaching simulation for the QNX Global Hackathon 2026, category **Robotics & Medical**. Not a medical device, not certified, no clinical use. See [docs/DISCLAIMER.md](docs/DISCLAIMER.md).

Target: **QNX 8.0 (QNX Everywhere SDP 8.0), x86_64 QEMU quick start image**. Toolchain: native `gcc`/`clang` on the QNX Developer Desktop, or `qcc -Vgcc_ntox86_64` from an Ubuntu host. Step by step: [docs/RUN_ON_QNX.md](docs/RUN_ON_QNX.md).

---

## Verified on QNX 8.0

Built with `qcc` (QNX SDP 8.0, `gcc_ntox86_64`) on a Windows host and run on a QNX 8.0 x86_64 VM (VirtualBox image made with `mkqnximage`). `scripts/qnx_smoke_test.sh` on the target: **QNX SMOKE TEST PASSED** ([docs/qnx_session.log](docs/qnx_session.log)).

| Fault injected on QNX 8.0 | Supervisor reaction (fault to pump stopped, in a VM) |
|---|---|
| Downstream occlusion | stopped, reason OCCLUSION, about 0.8 s (mostly simulated pressure build-up) |
| Air in line | stopped, reason AIR_IN_LINE, about 11 to 28 ms |
| Controller frozen (SIGSTOP) | stopped, reason HEARTBEAT_LOST, about 0.2 s |
| Flow sensor stuck | stopped, reason IMPLAUSIBLE_FLOW, about 0.1 s |
| Audit log edited | `auditd -V` reports the tampered line |

Teaching simulation only. Not a medical device, not certified, no clinical use.

## The idea in one minute

Most software bugs in a device do not announce themselves. A controller can freeze, a sensor can stick at a believable value, a motor driver can run away. The usual answer in safety-critical design is a **second, independent channel**: a separate piece of software with higher priority, its own view of the hardware and its own way to stop it, which does not trust the main controller at all.

QNX is built for exactly this. Every driver and service is a separate process, processes talk through synchronous messages, priorities are strict, and a hung process cannot take the others down. InfusionGuard uses those features to build a small, visible version of that pattern:

- **pumpsim** is the pump hardware: a resource manager at `/dev/pump0`. You can `cat /dev/pump0`.
- **flowctl** is the normal controller: a PID loop on a 50 ms timer pulse.
- **safetyd** is the independent supervisor: priority 60 versus the controller's 40, its own channel, its own file descriptor on `/dev/pump0`, a 20 ms tick, and the right to issue `EMERGENCY_STOP` at any time.
- **alarmd** turns trips into prioritised alarms that **latch** until a person acknowledges them.
- **auditd** writes every event into a **SHA-256 hash chain**, so editing or deleting a single line is detected.

Then we break things on purpose (occlusion, air in line, frozen controller, stuck sensor, runaway motor, drive slip) and watch the supervisor stop the pump, measure how long it took, and record the evidence.

## Architecture

```
                         QNX 8.0 (QEMU x86_64)                                   Host PC
 +--------------------------------------------------------------------------+
 |                                                                          |
 |  flowctl  (prio 40)          safetyd  (prio 60)  "independent channel"   |
 |  +----------------+          +-----------------------------+             |
 |  | timer pulse    |  pulse   | own named channel           |             |
 |  | 50 ms          |--------->|  <- heartbeat pulses        |             |
 |  | PID on flow    | heartbeat|  <- 20 ms timer pulses      |             |
 |  +-------+--------+          |  <- REARM / QUERY messages  |             |
 |          | devctl            | rules: occlusion, air,      |             |
 |          | SET_RATE          | over-infusion, implausible  |             |
 |          v                   | flow, heartbeat loss        |             |
 |  +----------------+  devctl  +---+-------------+-----------+             |
 |  | /dev/pump0     |<---------+   | MsgSend     | MsgSend                 |
 |  | pumpsim resmgr | GET_STATE    v             v                         |
 |  | (prio 50)      | E-STOP   alarmd (30)    auditd (20)                  |
 |  | motor, syringe,|          latch/ack      SHA-256 chain   -> slog2     |
 |  | pressure, air  |          -> /pps or file  audit.jsonl    anchors      |
 |  +----------------+                                                      |
 |        ^  cat /dev/pump0          faultctl (CLI)       ui_tcp ---------- TCP JSON ---> dash_server.py
 |        +-------------------------- inject faults,      state + audit <-- commands ---  dashboard.html
 |                                    reset, ack                            |
 +--------------------------------------------------------------------------+
```

Order of actions on a trip, by design: **stop the motor first** (devctl `EMERGENCY_STOP`), then raise the alarm, then write the audit record. Only safetyd can release the e-stop again, and only when an operator asks it to re-arm.

## Fault demo: what happens and how fast

Each fault is injected with `faultctl <fault>`. Times are from fault injection to the moment pumpsim latched the motor stop, as recorded by the system itself (`fault_to_stop_ms` in the audit log).

**These numbers were measured on a Linux development machine with the Linux stand-in build (5 runs each, `REPEAT=5 bash tests/smoke_test.sh`), not on QNX.** QNX numbers in the VM go in [docs/EVIDENCE.md](docs/EVIDENCE.md) once captured. VM numbers include virtualization jitter and are not real-time guarantees.

| Fault (`faultctl ...`) | What it simulates | Rule that trips | Fault to stop, Linux (min / mean / max ms) | Why that long |
|---|---|---|---|---|
| `air` | bubble reaches the air-in-line detector | AIR_IN_LINE, 1 tick | 8.0 / 15.3 / 23.4 | next 10 ms sensor sample plus next 20 ms tick |
| `slip` | plunger disengaged, motor turns but no flow | IMPLAUSIBLE_FLOW (sensor vs motor) for 5 ticks | 92.7 / 97.5 / 104.7 | 5 ticks of 20 ms |
| `stuck` | flow sensor output frozen | IMPLAUSIBLE_FLOW (reading frozen for 10 samples) | 93.8 / 102.2 / 117.2 | 10 samples of 10 ms |
| `hang` | flow controller frozen with SIGSTOP | HEARTBEAT_LOST, 200 ms | 174.9 / 191.0 / 205.8 | 200 ms timeout counted from the last heartbeat, which came up to 50 ms before the fault |
| `runaway` | motor ignores commands, runs at 3x | OVER_INFUSION (flow above 125% for 10 ticks) | 188.9 / 199.2 / 209.9 | 10 ticks of 20 ms |
| `occlusion` | downstream line blocked | OCCLUSION (pressure above 300 mmHg for 2 ticks) | 799.3 / 807.0 / 811.8 | mostly simulated physics: pressure needs about 0.76 s to rise from 48 to 300 mmHg |

Once a rule has tripped, the stop itself (one devctl round trip to pumpsim) took about 0.1 to 0.2 ms on Linux (`detect_to_stop_ms` in the audit log).

After every trip the high-priority alarm **stays latched** after `faultctl reset` until `faultctl ack`; the smoke test checks this for every fault.

## Evidence of QNX use

| What | Where |
|---|---|
| Resource manager `/dev/pump0` (`resmgr_attach`, `io_read`, `io_devctl`, dispatch loop) | [src/qnx/pumpsim_resmgr.c](src/qnx/pumpsim_resmgr.c): `io_read()` line 40, `io_devctl()` line 65, `resmgr_attach()` line 114, `dispatch_block()` loop line 122 |
| Custom devctl commands `SET_RATE`, `GET_STATE`, `INJECT_FAULT`, `EMERGENCY_STOP`, `RESET` (`__DIOT`, `__DIOF`, `__DIOTF`, `__DION`) | [src/platform/pump_dev.h](src/platform/pump_dev.h), client side `devctl()` in [src/qnx/pump_client_qnx.c](src/qnx/pump_client_qnx.c) |
| Named channels and synchronous message passing (`name_attach`, `name_open`, `MsgReceive`, `MsgReply`, `MsgError`, `MsgSend`) | [src/qnx/ig_os_qnx.c](src/qnx/ig_os_qnx.c): lines 55, 90, 108, 129, 143, 150 |
| Pulses: heartbeat (`MsgSendPulse`) and periodic timer pulses (`ChannelCreate`, `ConnectAttach`, `SIGEV_PULSE_INIT`, `timer_create`) | [src/qnx/ig_os_qnx.c](src/qnx/ig_os_qnx.c): lines 60, 73, 77, 78, 155; heartbeat sent in [src/qnx/flowctl.c](src/qnx/flowctl.c) line 72 |
| One receive loop handling timer pulses, heartbeat pulses and messages; e-stop on its own fd | [src/qnx/safetyd.c](src/qnx/safetyd.c), e-stop at line 148 |
| Strict priorities (`pthread_setschedparam`, `SCHED_FIFO`): safetyd 60 > pumpsim 50 > flowctl 40 > alarmd 30 > auditd 20 | [src/platform/ig_proto.h](src/platform/ig_proto.h) line 22, [src/platform/ig_common.c](src/platform/ig_common.c) |
| slog2 logging (`slog2_register`, `slog2f`), audit chain head anchored to slog2 | [src/qnx/ig_log_qnx.c](src/qnx/ig_log_qnx.c) lines 29 and 43; read with `slog2info -b infusionguard` |
| PPS publishing of the alarm banner (if `/pps` exists on the image) | [src/qnx/alarmd.c](src/qnx/alarmd.c) line 40 |
| Build for QNX 8.0 | `make qnx-native` (on the VM) or `make qnx` (`qcc -Vgcc_ntox86_64`, links `-lslog2 -lsocket`) in the [Makefile](Makefile) |
| Run on QNX 8.0 QEMU | [docs/RUN_ON_QNX.md](docs/RUN_ON_QNX.md), [scripts/qnx_smoke_test.sh](scripts/qnx_smoke_test.sh), captured output in [docs/qnx_session.log](docs/qnx_session.log) |
| Demo video | YouTube link: _to be added_ |

Every QNX call group in the source carries a comment with its qnx.com documentation link.

## Build and run

### On Linux (development build, no QNX needed)

```sh
make linux          # builds build/linux/bin/{pumpsim,flowctl,safetyd,alarmd,auditd,faultctl,ui_tcp}
make test           # 202 unit tests + multi-process smoke test + dashboard endpoint test
sh scripts/start_all.sh
build/linux/bin/faultctl status
build/linux/bin/faultctl occlusion
build/linux/bin/faultctl watch      # live view, Ctrl+C to quit
sh scripts/stop_all.sh
```

On Linux there are no resource managers or QNX channels, so `src/posix/` provides stand-ins with the same blocking send/receive/reply behaviour (Unix-domain `SOCK_SEQPACKET` sockets and a timer thread). The Linux build is a development aid only. The submission target is QNX 8.0.

### On QNX 8.0

Follow [docs/RUN_ON_QNX.md](docs/RUN_ON_QNX.md). Short version, on the VM as root:

```sh
make qnx-native
sh scripts/qnx_smoke_test.sh 2>&1 | tee docs/qnx_session.log
```

### Dashboard

```sh
python3 host/dash_server.py                     # on the host PC, listens on 0.0.0.0:7070 and :8080
sh scripts/run_demo.sh build/qnx-native/bin 192.168.122.1   # on the VM: host bridge IP
# open http://localhost:8080
```

The dashboard shows flow and pressure charts, the alarm banner, the supervisor state, the last reaction time and the audit tail, and has buttons that inject faults on the target. Python 3 standard library and plain JavaScript only, no internet needed.

## Repository layout

```
src/core/      pure C, no OS calls, fully unit tested
               pump_model  pid  safety_rules  alarm_fsm  audit_chain  sha256
src/platform/  interfaces (ig_os.h, ig_log.h, pump_dev.h, ig_proto.h) + portable glue
src/qnx/       the programs, plus the real QNX implementation of the interfaces
               pumpsim_resmgr flowctl safetyd alarmd auditd faultctl ui_tcp
               ig_os_qnx ig_log_qnx pump_client_qnx
src/posix/     Linux stand-ins (development only)
tests/         unit tests, smoke_test.sh, dash_test.sh
host/          dash_server.py, dashboard.html
scripts/       start_all.sh stop_all.sh run_demo.sh qnx_smoke_test.sh
stubs/         stand-in QNX headers for `make qnx-syntax` (not the real SDK)
docs/          RUN_ON_QNX.md EVIDENCE.md DISCLAIMER.md qnx_session.log
```

## Tests

| Command | What it checks | Status |
|---|---|---|
| `make unit` | pump physics, PID, every safety rule incl. timing edges, alarm latching/ack, SHA-256 known-answer vectors, audit chain tamper cases (edit, re-hash, delete, reorder) | passes on Linux |
| `make smoke` | all 6 processes; 6 faults each stop the pump within a deadline with the right reason; alarm latches; audit verifies, then fails after editing or deleting a line | passes on Linux (stand-in IPC) |
| `make dash-test` | every dashboard HTTP endpoint with curl, and a fault command travelling from the web page to the target | passes on Linux |
| `make qnx-syntax` | QNX code paths are consistent with our own stub headers | passes; this is NOT a real QNX compile |
| `make qnx-native` / `make qnx` + `scripts/qnx_smoke_test.sh` | the real thing on QNX 8.0 | see docs/qnx_session.log |

## Honest status

- Core logic, the Linux multi-process system and the dashboard are built and tested on Linux.
- The QNX-specific code (resource manager, message passing, pulses, slog2) was written from the QNX 8.0 documentation and syntax-checked against stub headers. Whether it compiles and runs on QNX 8.0 is shown only by [docs/qnx_session.log](docs/qnx_session.log) and the video.

## How this was built (AI-assisted)

This project was built by Aadarsh Ranjith with heavy help from AI coding agents (Anthropic's Claude), in a "vibe coding" workflow: Aadarsh chose the problem and the design goals (independent safety channel, alarms that latch, evidence you can trust), the agents wrote most of the C, tests, scripts and docs on a Linux machine without the QNX SDK, and Aadarsh built and ran it on the QNX 8.0 VM, fed compile errors back, and recorded the demo. A research agent checked QNX API names against the 8.0 documentation (for example the `<sys/slog2.h>` header and `-lsocket`). Everything the AI wrote was tested where it could be (Linux unit and system tests) and is labelled where it could not be (QNX-only code).

## Video shot list (under 3 minutes)

1. **0:00 to 0:15** QNX VM terminal: `uname -a` showing QNX 8.0, then one sentence: "an infusion pump simulation where an independent supervisor process can always stop the pump."
2. **0:15 to 0:35** `sh scripts/start_all.sh`, then `pidin | grep -E "pump|flow|safety|alarm|audit"`: five separate processes. `cat /dev/pump0`: the pump is a file.
3. **0:35 to 0:50** Architecture diagram from this README (5 seconds), point at "prio 60 vs 40" and "own channel".
4. **0:50 to 1:20** Browser dashboard next to the VM terminal. Click **Occlusion**: pressure climbs past the dashed 300 line, banner turns red, pump STOPPED, reaction time shown.
5. **1:20 to 1:45** In the VM: `faultctl hang` (the controller is frozen with SIGSTOP). `pidin` shows flowctl STOPPED, the supervisor still stops the pump about 200 ms later.
6. **1:45 to 2:05** `faultctl reset`: the alarm stays LATCHED until `faultctl ack`. Then **Air in line** and **Stuck sensor** quickly from the dashboard.
7. **2:05 to 2:30** `slog2info -b infusionguard | tail`, then `auditd -V /tmp/infusionguard/audit.jsonl` (AUDIT OK), edit one line, run again (AUDIT TAMPERED line=5).
8. **2:30 to 2:50** Close: what QNX gave us (process isolation, message passing, pulses, priorities, resource managers) and the disclaimer card: "teaching simulation, not a medical device".

No music. Keep the VM terminal visible in the first 20 seconds.

## License

MIT, see [LICENSE](LICENSE). Copyright (c) 2026 Aadarsh Ranjith.
