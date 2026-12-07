CC ?= cc
SCANNER ?= wayland-scanner
BUILD ?= build
CPPFLAGS += -I. -I$(BUILD) -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/policy.o $(BUILD)/render.o $(BUILD)/native-owner.o $(BUILD)/native-execute.o $(BUILD)/mxsfb-execute.o $(BUILD)/decoded-geometry.o $(BUILD)/panel-geometry.o $(BUILD)/panel-execute.o $(BUILD)/abi.o
.PHONY: all check device protocols
all: $(BUILD)/le2d-native-visible-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c visible.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/native-%.o: ../native-decoded/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/mxsfb-%.o: ../mxsfb/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/decoded-%.o: ../decoded/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/panel-%.o: ../csc-panel/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: ../mxsfb/abi.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-native-visible-host: $(COMMON) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-native-visible-host "$(FIXTURE)"
$(BUILD)/%-client-protocol.h: protocols/%.xml | $(BUILD)
	$(SCANNER) client-header $< $@
$(BUILD)/%-protocol.c: protocols/%.xml | $(BUILD)
	$(SCANNER) private-code $< $@
$(BUILD)/%-protocol.o: $(BUILD)/%-protocol.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
HEADERS = $(BUILD)/xdg-shell-client-protocol.h $(BUILD)/linux-dmabuf-client-protocol.h $(BUILD)/presentation-time-client-protocol.h
PROTOCOLS = $(BUILD)/xdg-shell-protocol.o $(BUILD)/linux-dmabuf-protocol.o $(BUILD)/presentation-time-protocol.o
protocols: $(HEADERS) $(PROTOCOLS)
$(BUILD)/client.o: client.c visible.h $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/producer_release.o: ../native-decoded/producer_release.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/gst_producer.o: ../decoded/gst_producer.c ../decoded/fixture.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
# Compile/link only. Never execute a client/device output or --help.
device: $(BUILD)/le2d-native-visible-device
$(BUILD)/le2d-native-visible-device: $(COMMON) $(BUILD)/mxsfb-linux.o $(BUILD)/decoded-linux.o $(BUILD)/panel-linux.o $(BUILD)/decoded-snapshot.o $(BUILD)/gst_producer.o $(BUILD)/producer_release.o $(BUILD)/client.o $(PROTOCOLS)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(GST_LIBS) -o $@
