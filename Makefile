# Native Fedora build. Windows builds stay in dell-210mhz-toolkit/build.ps1.
CC = gcc
SRC := dell-210mhz-toolkit/src
BUILD := build
CPPFLAGS += -I$(SRC)
CFLAGS ?= -O2 -g
WARN := -std=c11 -Wall -Wextra -Werror
HARDEN ?= -fhardened
COMPILE = $(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(HARDEN)
CORE := $(SRC)/hardware.h $(SRC)/vbios.h $(SRC)/sha256.h

.PHONY: test-portable
test-portable: $(BUILD)/test_portable
	./$<

$(BUILD):
	mkdir -p $@

$(BUILD)/test_portable: tests/test_portable.c $(CORE) | $(BUILD)
	$(COMPILE) $< $(LDFLAGS) -o $@
