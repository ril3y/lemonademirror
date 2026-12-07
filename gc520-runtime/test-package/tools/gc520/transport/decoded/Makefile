CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/geometry.o $(BUILD)/snapshot.o $(BUILD)/execute.o $(BUILD)/panel-geometry.o $(BUILD)/panel-execute.o $(BUILD)/abi.o
.PHONY: all check device check-caps
all: $(BUILD)/le2d-decoded-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c decoded.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/panel-%.o: ../csc-panel/%.c ../csc-panel/panel.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: ../tests/abi.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-decoded-host: $(COMMON) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-decoded-host
# Explicit compile/link ONLY; no rule executes a device ELF, including --help.
device: $(BUILD)/le2d-decoded-device
$(BUILD)/gst_producer.o: gst_producer.c gst_producer.h fixture.h decoded.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/device.o: device.c gst_producer.h fixture.h decoded.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-decoded-device: $(COMMON) $(BUILD)/linux.o $(BUILD)/panel-linux.o $(BUILD)/gst_producer.o $(BUILD)/device.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(GST_LIBS) -o $@
# Explicit native-only core caps regression; no codec/plugin is instantiated.
$(BUILD)/caps_host.o: caps_host.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-caps-host: $(BUILD)/caps_host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(GST_LIBS) -o $@
check-caps: $(BUILD)/le2d-caps-host
	python3 caps_check.py $(BUILD)/le2d-caps-host
