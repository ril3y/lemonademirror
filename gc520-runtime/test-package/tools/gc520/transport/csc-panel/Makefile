CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/geometry.o $(BUILD)/execute.o $(BUILD)/json.o $(BUILD)/abi.o
HEADERS = panel.h ../include/le2d_transport.h ../../m0/include/lumenos_etna2d.h golden.h
.PHONY: all check device clean
# Default compiles only a native fake-UAPI checker, never a target runner.
all: $(BUILD)/le2d-csc-panel-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: ../tests/abi.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-csc-panel-host: $(COMMON) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
# Compile/link only; no rule executes this file, including --help.
device: $(BUILD)/le2d-csc-panel-device
$(BUILD)/le2d-csc-panel-device: $(COMMON) $(BUILD)/linux.o $(BUILD)/device.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-csc-panel-host
clean:
	rm -f $(BUILD)/*.o $(BUILD)/le2d-csc-panel-host $(BUILD)/le2d-csc-panel-device
