CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/json.o $(BUILD)/abi.o $(BUILD)/execute.o $(BUILD)/panel-geometry.o $(BUILD)/panel-execute.o
.PHONY: all check device
all: $(BUILD)/le2d-mxsfb-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c mxsfb.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/panel-%.o: ../csc-panel/%.c ../csc-panel/panel.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/decoded-linux.o: ../decoded/linux.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: abi.c mxsfb.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-mxsfb-host: $(COMMON) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-mxsfb-host
# Compile/link only, never execute a device ELF, including --help.
device: $(BUILD)/le2d-mxsfb-device
$(BUILD)/le2d-mxsfb-device: $(COMMON) $(BUILD)/linux.o $(BUILD)/decoded-linux.o $(BUILD)/panel-linux.o $(BUILD)/abi.o $(BUILD)/device.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
