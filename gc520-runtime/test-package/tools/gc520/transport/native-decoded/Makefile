CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/owner.o $(BUILD)/execute.o $(BUILD)/mxsfb-execute.o $(BUILD)/decoded-geometry.o $(BUILD)/panel-geometry.o $(BUILD)/panel-execute.o $(BUILD)/abi.o
.PHONY: all check device
all: $(BUILD)/le2d-native-decoded-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c native.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/mxsfb-%.o: ../mxsfb/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/decoded-%.o: ../decoded/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/panel-%.o: ../csc-panel/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: ../mxsfb/abi.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-native-decoded-host: $(COMMON) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-native-decoded-host "$(FIXTURE)"
$(BUILD)/producer_release.o: producer_release.c native.h ../decoded/gst_producer.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/gst_producer.o: ../decoded/gst_producer.c ../decoded/fixture.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/device.o: device.c native.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
# Explicit compile/link only, never execute device outputs or --help.
device: $(BUILD)/le2d-native-decoded-device
$(BUILD)/le2d-native-decoded-device: $(COMMON) $(BUILD)/mxsfb-linux.o $(BUILD)/decoded-linux.o $(BUILD)/panel-linux.o $(BUILD)/decoded-snapshot.o $(BUILD)/gst_producer.o $(BUILD)/producer_release.o $(BUILD)/device.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(GST_LIBS) -o $@

# Explicit native-only release fault test. The actual release C module is
# linked against mocks for EVERY GStreamer/system call, no GStreamer DSOs.
$(BUILD)/release_host.o: release_host.c native.h ../decoded/gst_producer.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-native-release-host: $(BUILD)/producer_release.o $(BUILD)/release_host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -Wl,--wrap=munmap,--wrap=close,--wrap=gst_mini_object_unref,--wrap=gst_object_unref,--wrap=gst_element_set_state -o $@
check-release: $(BUILD)/le2d-native-release-host
	python3 check_release.py $(BUILD)/le2d-native-release-host
