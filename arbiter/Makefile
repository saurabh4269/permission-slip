# Sleeper Agent arbiter.
#   make host                 host build + unit tests (macOS/Linux cc)
#   make qnx ARCH=x86_64      QNX build for QEMU
#   make qnx ARCH=aarch64le   QNX build for the Pi 5
# `make qnx` uses qcc if the QNX SDP 8.0 is sourced; otherwise it runs the build through the
# script named by QNX_WRAPPER (usage: <wrapper> <host-dir> '<command>', e.g. a Docker image with the SDP).
CORE   := src/core/kin.c src/core/config.c src/core/validate.c src/core/arbiter.c src/core/ik.c
CFLAGS_COMMON := -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 -g -Iinclude -Isrc/qnx

HOSTCC ?= cc
host: build/host/test_core build/host/policy_sim build/host/chunkcheck
	./build/host/test_core ../config/workspace.conf

build/host/test_core: $(CORE) src/bus/bus.c src/bus/tick.c tests/test_core.c include/*.h
	@mkdir -p $(@D)
	$(HOSTCC) $(CFLAGS_COMMON) -fsanitize=address,undefined $(CORE) src/bus/bus.c src/bus/tick.c tests/test_core.c -lm -o $@

build/host/chunkcheck: $(CORE) src/host/chunkcheck.c include/*.h
	@mkdir -p $(@D)
	$(HOSTCC) $(CFLAGS_COMMON) $(CORE) src/host/chunkcheck.c -lm -o $@

build/host/policy_sim: $(CORE) src/qnx/policy_sim.c include/*.h
	@mkdir -p $(@D)
	$(HOSTCC) $(CFLAGS_COMMON) $(CORE) src/qnx/policy_sim.c -lm -o $@

ARCH ?= x86_64
QCC  := qcc -Vgcc_nto$(ARCH)
QOUT := build/$(ARCH)
QBINS := $(QOUT)/arbiterd $(QOUT)/policy_link $(QOUT)/ui_link $(QOUT)/jobctl $(QOUT)/policy_sim \
         $(QOUT)/sa_probe $(QOUT)/test_core

qnx:
	@if command -v qcc >/dev/null 2>&1; then $(MAKE) qnx-inner ARCH=$(ARCH); \
	elif [ -n "$$QNX_WRAPPER" ]; then "$$QNX_WRAPPER" .. 'make -C arbiter qnx-inner ARCH=$(ARCH)'; \
	else echo 'qcc not found: source qnxsdp-env.sh from QNX SDP 8.0, or set QNX_WRAPPER' >&2; exit 1; fi

qnx-inner: $(QBINS)

$(QOUT)/arbiterd: $(CORE) src/bus/bus.c src/bus/tick.c src/qnx/arbiterd.c third_party/sts3215/sts_client.c include/*.h
	@mkdir -p $(@D)
	$(QCC) $(CFLAGS_COMMON) -Ithird_party/sts3215 $(CORE) src/bus/bus.c src/bus/tick.c third_party/sts3215/sts_client.c src/qnx/arbiterd.c -lsecpol -lm -o $@
$(QOUT)/policy_link: src/qnx/policy_link.c src/qnx/link_common.c
	@mkdir -p $(@D)
	$(QCC) $(CFLAGS_COMMON) $^ -lsocket -o $@
$(QOUT)/ui_link: src/qnx/ui_link.c src/qnx/link_common.c
	@mkdir -p $(@D)
	$(QCC) $(CFLAGS_COMMON) $^ -lsocket -o $@
$(QOUT)/jobctl: src/qnx/jobctl.c
	@mkdir -p $(@D)
	$(QCC) $(CFLAGS_COMMON) $^ -o $@
$(QOUT)/policy_sim: src/qnx/policy_sim.c $(CORE)
	@mkdir -p $(@D)
	$(QCC) $(CFLAGS_COMMON) $^ -lm -lsocket -o $@
$(QOUT)/sa_probe: src/qnx/sa_probe.c
	@mkdir -p $(@D)
	$(QCC) $(CFLAGS_COMMON) $^ -o $@
$(QOUT)/test_core: $(CORE) src/bus/bus.c src/bus/tick.c third_party/sts3215/sts_client.c tests/test_core.c
	@mkdir -p $(@D)
	$(QCC) $(CFLAGS_COMMON) -Ithird_party/sts3215 $^ -lm -lsocket -o $@

# the sts3215 driver repo (GitHub: ghost-in-the-servo): STS3215_DIR, else a sibling of this repo
STS3215_DIR ?= $(firstword $(wildcard ../../sts3215 ../../ghost-in-the-servo))
vendor-sts3215:
	@test -n "$(STS3215_DIR)" || { echo "set STS3215_DIR to the sts3215 driver repo"; exit 1; }
	cp $(STS3215_DIR)/include/sts3215.h $(STS3215_DIR)/src/client/sts_client.c third_party/sts3215/

clean:
	rm -rf build
.PHONY: host qnx qnx-inner clean vendor-sts3215
