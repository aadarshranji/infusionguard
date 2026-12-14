# InfusionGuard - teaching simulation of an infusion pump with an independent
# safety supervisor. Not a medical device.
#
#   make linux        build all programs for Linux (development stand-ins)   -> build/linux/bin
#   make test         unit tests + multi-process smoke test on Linux
#   make qnx          cross-compile for QNX 8.0 x86_64 with qcc (host with SDP 8.0) -> build/qnx/bin
#   make qnx-native   build ON the QNX VM with its own gcc/clang (make qnx-native CC=clang)
#   make qnx-syntax   syntax-check the QNX sources on Linux against stubs/qnx_include
#   make clean

PROGS     := pumpsim flowctl safetyd alarmd auditd faultctl ui_tcp
CORE      := src/core/pump_model.c src/core/pid.c src/core/safety_rules.c \
             src/core/audit_chain.c src/core/sha256.c src/core/alarm_fsm.c
PLATFORM  := src/platform/ig_common.c src/platform/pumpdev_core.c src/qnx/ig_client.c
POSIX_OS  := src/posix/ig_os_posix.c src/posix/ig_log_posix.c src/posix/pump_client_posix.c
QNX_OS    := src/qnx/ig_os_qnx.c src/qnx/ig_log_qnx.c src/qnx/pump_client_qnx.c
DAEMONS   := src/qnx/flowctl.c src/qnx/safetyd.c src/qnx/alarmd.c src/qnx/auditd.c \
             src/qnx/faultctl.c src/qnx/ui_tcp.c
HEADERS   := $(wildcard src/*/*.h)

CFLAGS_COMMON := -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter

# ---------- Linux ----------
CC        ?= gcc
LBIN      := build/linux/bin
LINUX_CC  := gcc
LINUX_LIBS := -lpthread -lm

linux: $(addprefix $(LBIN)/,$(PROGS))

$(LBIN)/pumpsim: src/posix/pumpsim_posix.c $(CORE) $(PLATFORM) $(POSIX_OS) $(HEADERS)
	@mkdir -p $(LBIN)
	$(LINUX_CC) $(CFLAGS_COMMON) -o $@ src/posix/pumpsim_posix.c $(CORE) $(PLATFORM) $(POSIX_OS) $(LINUX_LIBS)

$(LBIN)/%: src/qnx/%.c $(CORE) $(PLATFORM) $(POSIX_OS) $(HEADERS)
	@mkdir -p $(LBIN)
	$(LINUX_CC) $(CFLAGS_COMMON) -o $@ $< $(CORE) $(PLATFORM) $(POSIX_OS) $(LINUX_LIBS)

# ---------- unit tests + smoke test ----------
TBIN  := build/tests
TESTS := test_pump test_rules test_alarm_fsm test_audit_chain

$(TBIN)/%: tests/%.c $(CORE) $(HEADERS) tests/tinytest.h
	@mkdir -p $(TBIN)
	$(LINUX_CC) $(CFLAGS_COMMON) -o $@ $< $(CORE) -lm

unit: $(addprefix $(TBIN)/,$(TESTS))
	@echo "== unit tests =="
	@fail=0; for t in $(TESTS); do ./$(TBIN)/$$t || fail=1; done; \
	 if [ $$fail -ne 0 ]; then echo "UNIT TESTS FAILED"; exit 1; fi; echo "UNIT TESTS PASSED"

smoke: linux
	@echo "== multi-process smoke test (Linux) =="
	@bash tests/smoke_test.sh

dash-test: linux
	@echo "== dashboard endpoint test =="
	@bash tests/dash_test.sh

test: unit smoke dash-test
	@echo "ALL TESTS PASSED"

# ---------- QNX ----------
QNX_SRCS_ALL := $(CORE) $(PLATFORM) $(QNX_OS)
QNX_LIBS     := -lslog2 -lsocket -lm

# Cross-compile on an Ubuntu host after: source ~/qnx800/qnxsdp-env.sh
QBIN   := build/qnx/bin
QCC    ?= qcc
QFLAGS := -Vgcc_ntox86_64 $(CFLAGS_COMMON)

qnx:
	@command -v $(QCC) >/dev/null || { echo "qcc not found: run 'source ~/qnx800/qnxsdp-env.sh' first"; exit 1; }
	@mkdir -p $(QBIN)
	$(QCC) $(QFLAGS) -o $(QBIN)/pumpsim src/qnx/pumpsim_resmgr.c $(QNX_SRCS_ALL) $(QNX_LIBS)
	@for p in flowctl safetyd alarmd auditd faultctl ui_tcp; do \
	  echo "$(QCC) ... -o $(QBIN)/$$p src/qnx/$$p.c"; \
	  $(QCC) $(QFLAGS) -o $(QBIN)/$$p src/qnx/$$p.c $(QNX_SRCS_ALL) $(QNX_LIBS) || exit 1; done
	@echo "QNX binaries in $(QBIN). Copy to the VM: scp -r $(QBIN) qnxuser@VM_IP:/data/home/qnxuser/ig"

# Native build on the QNX 8.0 VM (QNX Developer Desktop has gcc/clang/make).
NBIN := build/qnx-native/bin
qnx-native:
	@uname -s | grep -qi qnx || echo "warning: this does not look like QNX (uname -s = $$(uname -s))"
	@mkdir -p $(NBIN)
	$(CC) $(CFLAGS_COMMON) -o $(NBIN)/pumpsim src/qnx/pumpsim_resmgr.c $(QNX_SRCS_ALL) $(QNX_LIBS)
	@for p in flowctl safetyd alarmd auditd faultctl ui_tcp; do \
	  echo "$(CC) ... -o $(NBIN)/$$p src/qnx/$$p.c"; \
	  $(CC) $(CFLAGS_COMMON) -o $(NBIN)/$$p src/qnx/$$p.c $(QNX_SRCS_ALL) $(QNX_LIBS) || exit 1; done
	@echo "built in $(NBIN)"

# Syntax check of the QNX code paths on Linux. Only proves the code matches our
# own stub headers (stubs/qnx_include), NOT that it compiles with the real SDP.
qnx-syntax:
	@echo "== QNX syntax check against stub headers (not a real QNX compile) =="
	@for f in src/qnx/pumpsim_resmgr.c $(QNX_OS) $(DAEMONS) src/qnx/ig_client.c $(CORE) src/platform/*.c; do \
	  gcc -std=gnu11 -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Werror \
	      -D__QNX__ -D__QNXNTO__ -Istubs/qnx_include $$f || { echo "FAILED: $$f"; exit 1; }; \
	  echo "  ok  $$f"; done
	@echo "QNX SYNTAX CHECK PASSED (stub headers only)"

clean:
	rm -rf build

.PHONY: linux unit smoke dash-test test qnx qnx-native qnx-syntax clean
