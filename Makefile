.DEFAULT_GOAL := all
# Native Linux build. Windows builds stay in nv-210mhz-toolkit/build.ps1.
CC = gcc
SRC := nv-210mhz-toolkit/src/linux
CORE_DIR := nv-210mhz-toolkit/src/core
BUILD := build
CPPFLAGS += -I$(SRC)
CFLAGS ?= -O2 -g
WARN := -std=c11 -Wall -Wextra -Werror
HARDEN ?= -fhardened -Wno-hardened
COMPILE = $(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(HARDEN)
CORE := $(SRC)/hardware.h $(SRC)/vbios.h $(SRC)/sha256.h

.PHONY: test-portable
test-portable: $(BUILD)/test_portable $(BUILD)/test_curve
	./$<
	./$(BUILD)/test_curve 2>$(BUILD)/test_curve.log

$(BUILD):
	mkdir -p $@

$(BUILD)/test_portable: tests/test_portable.c $(CORE) $(SRC)/thermal_guard.h | $(BUILD)
	$(COMPILE) $< $(LDFLAGS) -o $@

.PHONY: test-cli
test-cli: $(BUILD)/mock_cli
	python3 tests/test_cli.py $<

$(BUILD)/mock_cli: $(SRC)/linux_main.c tests/mock_context.c $(CORE) $(SRC)/linux_gpu.h $(SRC)/cli.h | $(BUILD)
	$(COMPILE) -DDELL_NV_TEST_MODE $(filter %.c,$^) $(LDFLAGS) -o $@

.PHONY: all test test-gpu test-offline-parity test-live install uninstall
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin

all: $(BUILD)/dell-nv-210mhz-fix $(BUILD)/ab-clean-curve

$(BUILD)/dell-nv-210mhz-fix: $(SRC)/linux_main.c $(SRC)/linux_gpu.c $(CORE) $(SRC)/linux_gpu.h $(SRC)/cli.h | $(BUILD)
	$(COMPILE) $(filter %.c,$^) $(LDFLAGS) -ldl -o $@

install: all
	install -Dm755 $(BUILD)/dell-nv-210mhz-fix $(DESTDIR)$(BINDIR)/dell-nv-210mhz-fix
	install -Dm755 $(BUILD)/ab-clean-curve $(DESTDIR)$(BINDIR)/ab-clean-curve

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/dell-nv-210mhz-fix $(DESTDIR)$(BINDIR)/ab-clean-curve

test: all test-core test-portable test-cli test-gpu test-profiles test-offline-parity

.PHONY: test-core
test-core: $(BUILD)/test_core
	./$< evidence/runs/nvapi-running-vbios-20261109.bin

$(BUILD)/test_core: nv-210mhz-toolkit/tests/test_core.c $(CORE_DIR)/sha256.c $(CORE_DIR)/vbios_parse.c $(CORE_DIR)/ada_reloc.c $(CORE_DIR)/vbios_patch.c | $(BUILD)
	$(CC) -I$(CORE_DIR) $(CFLAGS) $(WARN) $(HARDEN) $^ $(LDFLAGS) -o $@

test-offline-parity: $(BUILD)/dell-nv-210mhz-fix
	./$< --help >/dev/null
	python3 tests/test_offline_parity.py $<

test-live: $(BUILD)/dell-nv-210mhz-fix
	./$< diagnose
	./$< check-reapply

test-gpu:
	CC="$(CC)" CFLAGS="$(CFLAGS) $(WARN)" bash tests/test_gpu.sh

.PHONY: test-profiles

$(BUILD)/ab-clean-curve: $(SRC)/ab_linux.c $(SRC)/curve.h $(SRC)/sha256.h | $(BUILD)
	$(COMPILE) $< $(LDFLAGS) -lm -o $@

test-profiles: $(BUILD)/ab-clean-curve
	python3 tests/test_profiles.py $<

$(BUILD)/test_curve: tests/test_curve.c $(SRC)/curve.h | $(BUILD)
	$(COMPILE) $< $(LDFLAGS) -lm -o $@
