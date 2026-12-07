CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/loop.o $(BUILD)/decoded-geometry.o $(BUILD)/panel-geometry.o
.PHONY: all check device
all: $(BUILD)/le2d-stream-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c stream.h corpus.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/decoded-%.o: ../decoded/%.c ../decoded/decoded.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/panel-%.o: ../csc-panel/%.c ../csc-panel/panel.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: ../tests/abi.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-stream-host: $(COMMON) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-stream-host
$(BUILD)/stream_gst.o: stream_gst.c stream_gst.h stream.h corpus.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/device.o: device.c stream_gst.h stream.h corpus.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
# Explicit compile/link ONLY. Never execute target files, including --help.
device: $(BUILD)/le2d-stream-device
$(BUILD)/le2d-stream-device: $(COMMON) $(BUILD)/decoded-snapshot.o $(BUILD)/decoded-execute.o $(BUILD)/panel-execute.o $(BUILD)/panel-linux.o $(BUILD)/decoded-linux.o $(BUILD)/abi.o $(BUILD)/stream_gst.o $(BUILD)/device.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(GST_LIBS) -o $@
