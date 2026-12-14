# Run InfusionGuard on QNX 8.0 (beginner guide)

Target: QNX 8.0 (QNX Everywhere, free non-commercial licence), x86_64 QEMU quick start image (QSTI), on an Ubuntu 22.04 or 24.04 host (Windows: use WSL, see the official codelab linked below).

Time needed: about 30 minutes once the VM boots. Copy each command exactly. After each step, compare with "You should see".

---

## Before you start (one time)

You need a running QNX 8.0 QEMU VM. If you do not have one yet, follow these official guides first:

- Get the free licence: https://qnx.github.io/codelabs/get-non-commercial-qnx-license/
- Set up the QEMU image on Ubuntu: https://qnx.github.io/codelabs/setup-qsti-qemu-on-ubuntu/
- Or on Windows with WSL: https://qnx.github.io/codelabs/qsti-qemu-on-wsl/

Logins on the image: `qnxuser` / `qnxuser` over ssh, `root` / `root` on the QEMU console.

---

## Path A (recommended): build ON the VM

The QNX image includes the QNX Developer Desktop with `gcc`, `clang` and `make`, so no cross-compiler is needed.

### 1. Start the VM (on your Ubuntu host)

```sh
source ~/qnx800/qnxsdp-env.sh
cd ~/qnx800/images/qemu        # or wherever your qemu folder is
mkqnximage --run
```

In a second host terminal:

```sh
source ~/qnx800/qnxsdp-env.sh
cd ~/qnx800/images/qemu
VM_IP=$(mkqnximage --getip)
echo $VM_IP
```

You should see: an address like `192.168.122.242`.

### 2. Copy the project to the VM (host terminal, inside the folder that contains `infusionguard`)

```sh
scp -r infusionguard qnxuser@$VM_IP:/data/home/qnxuser/
```

Password: `qnxuser`. (If the VM has internet you can instead `git clone <your repo URL>` on the VM.)

### 3. Log in and become root

```sh
ssh qnxuser@$VM_IP
su
```

Password for `su` is `root`. Root is needed because creating `/dev/pump0` and setting real-time priorities need it.

You should see: the prompt ends with `#`.

### 4. Check you are on QNX and have a compiler

```sh
cd /data/home/qnxuser/infusionguard
uname -a
which gcc clang cc make
```

You should see: `uname` starts with `QNX` and mentions `8.0`; at least one of gcc/clang/cc plus make.

### 5. Build

```sh
make qnx-native
```

If you only have clang: `make qnx-native CC=clang`.

You should see: one compiler line per program and then `built in build/qnx-native/bin`. No lines containing `error`.

### 6. Run the full check and save the evidence

```sh
sh scripts/qnx_smoke_test.sh 2>&1 | tee docs/qnx_session.log
```

You should see (numbers will differ):

```
===== STEP 1: Are we on QNX? =====
QNX localhost 8.0.0 ... x86pc x86_64
PASS: running on QNX
...
===== STEP 4: The resource manager /dev/pump0 (a device that is just a file) =====
crw-rw-rw-  1 root  root ... /dev/pump0
PASS: /dev/pump0 exists
$ cat /dev/pump0
flow_meas=119.8 mL/h flow_true=120.0 mL/h pressure=48 mmHg volume=0.070 mL ...
...
PASS: occlusion: pump stopped by safetyd, reason OCCLUSION, fault to stop 8xx ms (in a VM)
PASS: air: pump stopped by safetyd, reason AIR_IN_LINE, fault to stop 1x ms (in a VM)
PASS: hang: pump stopped by safetyd, reason HEARTBEAT_LOST, fault to stop 2xx ms (in a VM)
PASS: stuck: pump stopped by safetyd, reason IMPLAUSIBLE_FLOW, fault to stop 1xx ms (in a VM)
...
AUDIT OK lines=.. head=...
PASS: audit chain intact
AUDIT TAMPERED line=5 reason=hash mismatch ...
PASS: tampering detected

QNX SMOKE TEST PASSED
```

### 7. Copy the log back to your PC (host terminal)

```sh
scp qnxuser@$VM_IP:/data/home/qnxuser/infusionguard/docs/qnx_session.log infusionguard/docs/
```

Commit `docs/qnx_session.log` to the repo. This file is the main proof for the judges, so do not edit it by hand.

### 8. Live dashboard (for the video)

On the host, find the host's bridge address (usually `192.168.122.1`):

```sh
ip -4 addr show virbr0
python3 infusionguard/host/dash_server.py
```

Open http://localhost:8080 in the host browser.

On the VM (as root, in the project folder):

```sh
sh scripts/run_demo.sh build/qnx-native/bin 192.168.122.1
```

You should see: the dashboard says "live", the charts move, and each fault turns the banner red. You can also click the fault buttons in the browser.

Stop everything on the VM with `sh scripts/stop_all.sh`.

### 9. Useful commands for the video

```sh
pidin | grep -E "pumpsim|flowctl|safetyd|alarmd|auditd"   # separate processes
cat /dev/pump0                                            # the pump is a file
build/qnx-native/bin/faultctl watch                       # live view, Ctrl+C to quit
build/qnx-native/bin/faultctl hang                        # freeze the controller
slog2info -b infusionguard | tail -n 20                   # QNX system log
build/qnx-native/bin/auditd -V /tmp/infusionguard/audit.jsonl
```

---

## Path B: cross-compile on the Ubuntu host with qcc

```sh
source ~/qnx800/qnxsdp-env.sh
cd infusionguard
make qnx
scp -r build/qnx qnxuser@$VM_IP:/data/home/qnxuser/infusionguard/build/
```

Then on the VM run step 6 with: `sh scripts/qnx_smoke_test.sh build/qnx/bin 2>&1 | tee docs/qnx_session.log` (the scripts and source must also be on the VM, see step 2).

---

## Troubleshooting

| Problem | Fix |
|---|---|
| `ssh` refused or hangs | Use the QEMU console window, log in as `root` / `root`. Check the IP again with `mkqnximage --getip`. |
| `make: not found` or no gcc | Use Path B (cross-compile on the host). |
| Compile error mentioning `_IO_INPUT_PAYLOAD` or `_IO_OUTPUT_PAYLOAD` | In `src/qnx/pumpsim_resmgr.c` replace both with `_DEVCTL_DATA(msg->i)` and rebuild. |
| Any other compile error | Copy the full error text and send it to the builder. Do not try random fixes. |
| `cannot find -lslog2` | Remove `-lslog2` from `QNX_LIBS` in the Makefile and in `src/qnx/ig_log_qnx.c` make `ig_log_init` return -1 without calling slog2 (logs still go to the screen). Report it. |
| `resmgr_attach(/dev/pump0) failed` | You are not root. Run `su` (password `root`). |
| `could not set priority` warnings | Not root. Works anyway, but the priority story needs root. |
| Every fault says `pump not reachable` | pumpsim did not start. Read `/tmp/infusionguard/logs/pumpsim.log`. |
| Pump trips with HEARTBEAT_LOST right after start | flowctl did not start. Read `/tmp/infusionguard/logs/flowctl.log`. |
| Dashboard says "not connected" | The VM must reach the host: on the VM run `ping 192.168.122.1`. Check the host firewall allows port 7070 (`sudo ufw allow 7070`). Make sure dash_server.py is running on the host. |
| `slog2info -b infusionguard` prints nothing | Try `slog2info | grep -i -E "safetyd|pumpsim"`. |
| `sleep: bad number` in scripts | Edit `scripts/start_all.sh` and change `sleep 0.3` to `sleep 1`. |
