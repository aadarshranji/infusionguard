# Evidence of QNX use

This page collects the proof that InfusionGuard builds for and runs on QNX 8.0. Rows marked "to capture" are filled in by Aadarsh from the QNX VM.

## 1. QNX-specific code (written from the QNX 8.0 docs, each call group has its doc link in a comment)

| QNX feature | File and function |
|---|---|
| Resource manager at /dev/pump0 | src/qnx/pumpsim_resmgr.c: main() (dispatch_create, iofunc_func_init, resmgr_attach, dispatch loop), io_read(), io_devctl() |
| Custom devctl commands | src/platform/pump_dev.h (DCMD_PUMP_*), src/qnx/pump_client_qnx.c (devctl calls) |
| Named channels, send/receive/reply | src/qnx/ig_os_qnx.c: ig_chan_create() name_attach, ig_chan_receive() MsgReceive, ig_chan_reply() MsgReply/MsgError, ig_conn_send() MsgSend |
| Pulses and timer pulses | src/qnx/ig_os_qnx.c: ig_chan_timer() ConnectAttach + SIGEV_PULSE_INIT + timer_create; ig_conn_pulse() MsgSendPulse |
| Independent supervisor loop | src/qnx/safetyd.c: main() |
| Priorities | src/platform/ig_common.c ig_set_priority(), values in src/platform/ig_proto.h |
| slog2 | src/qnx/ig_log_qnx.c: ig_log_init() slog2_register, ig_log() slog2f |
| PPS (optional) | src/qnx/alarmd.c: publish() |

## 2. Build output on QNX (to capture)

- [ ] `uname -a` showing QNX 8.0
- [ ] `make qnx-native` (or `make qnx`) output with no errors
- [ ] compiler version line

## 3. Run output on QNX (to capture, all in docs/qnx_session.log via scripts/qnx_smoke_test.sh)

- [ ] `ls -l /dev/pump0` and `cat /dev/pump0`
- [ ] `ls /dev/name/local` showing ig_safetyd, ig_alarmd, ig_auditd
- [ ] `pidin` lines for the five processes
- [ ] four fault cases with PASS lines and fault_to_stop_ms
- [ ] `slog2info -b infusionguard` excerpt
- [ ] `auditd -V` OK, then TAMPERED after editing

## 4. Reaction times in the QNX VM (to capture)

Copy the `fault_to_stop_ms` values from docs/qnx_session.log. Label them "measured in a QEMU VM".

| Fault | Fault to stop in the VM (ms) | Linux reference, mean (ms) |
|---|---|---|
| occlusion | | 807.0 |
| air | | 15.3 |
| hang | | 191.0 |
| stuck | | 102.2 |

## 5. Video

- [ ] YouTube link:
- Timestamps: QNX terminal 0:00, pidin 0:15, occlusion 0:50, hang 1:20, audit tamper 2:05

## 6. What was tested where

| Part | Linux | QNX 8.0 |
|---|---|---|
| Core logic (202 unit tests) | passed | not run there (same C, no OS calls) |
| Multi-process smoke test | passed with Linux stand-ins | scripts/qnx_smoke_test.sh, result in docs/qnx_session.log |
| Dashboard endpoints | passed | dashboard runs on the host; ui_tcp runs on the VM |
| QNX code paths | syntax-checked against our own stub headers only | real compile and run: see sections 2 and 3 |
