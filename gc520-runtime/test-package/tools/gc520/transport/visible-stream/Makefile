CC ?= cc
SCANNER ?= wayland-scanner
BUILD ?= build
CPPFLAGS += -I. -I$(BUILD) -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes -ffunction-sections -fdata-sections
COMMON = $(BUILD)/ring.o $(BUILD)/policy.o $(BUILD)/native-owner.o $(BUILD)/mxsfb-execute.o $(BUILD)/decoded-geometry.o $(BUILD)/panel-geometry.o $(BUILD)/panel-execute.o $(BUILD)/abi.o
.PHONY: all check device
all:
	$(MAKE) -C ../visible-ring all
check:
	$(MAKE) -C ../visible-ring check FIXTURE="$(FIXTURE)"
$(BUILD):
	mkdir -p $@
$(BUILD)/ring.o: ../visible-ring/ring.c ../visible-ring/ring.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/policy.o: ../visible/policy.c | $(BUILD)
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
$(BUILD)/%-client-protocol.h: ../visible/protocols/%.xml | $(BUILD)
	$(SCANNER) client-header $< $@
$(BUILD)/%-protocol.c: ../visible/protocols/%.xml | $(BUILD)
	$(SCANNER) private-code $< $@
$(BUILD)/%-protocol.o: $(BUILD)/%-protocol.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
HEADERS = $(BUILD)/xdg-shell-client-protocol.h $(BUILD)/linux-dmabuf-client-protocol.h $(BUILD)/presentation-time-client-protocol.h
PROTOCOLS = $(BUILD)/xdg-shell-protocol.o $(BUILD)/linux-dmabuf-protocol.o $(BUILD)/presentation-time-protocol.o
$(BUILD)/device.o: device.c provider.h predictions.h ../visible-ring/ring.h $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/provider.o: provider.c provider.h ../visible-ring/ring.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(GST_CFLAGS) $(CFLAGS) -c $< -o $@
# COMPILE ONLY, never invoke any resulting device adapter (even native ISA).
device: $(BUILD)/le2d-visible-stream-33-device
$(BUILD)/le2d-visible-stream-33-device: $(COMMON) $(BUILD)/device.o $(BUILD)/provider.o $(BUILD)/mxsfb-linux.o $(BUILD)/decoded-linux.o $(BUILD)/panel-linux.o $(BUILD)/decoded-snapshot.o $(PROTOCOLS)
	$(CC) $(CFLAGS) $(LDFLAGS) -Wl,--gc-sections $^ $(GST_LIBS) -o $@
