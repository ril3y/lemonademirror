CC ?= cc
AR ?= ar
BUILD ?= build
CPPFLAGS += -Iinclude -isystem vendor/uapi -I../m0/include -I../m0/tests
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/rotate_owned.o $(BUILD)/foreign_v4l2.o $(BUILD)/result_json.o $(BUILD)/transport.o $(BUILD)/etna2d.o $(BUILD)/reference.o $(BUILD)/abi.o
HEADERS = tests/rotation_words.h include/le2d_transport.h ../m0/include/lumenos_etna2d.h vendor/uapi/drm/etnaviv_drm.h \
 vendor/uapi/linux/videodev2.h vendor/uapi/linux/v4l2-common.h vendor/uapi/linux/v4l2-controls.h vendor/uapi/linux/dma-buf.h
.PHONY: all check device clean
# Default target compiles ONLY the fake-device host checker.
all: $(BUILD)/le2d-transport-host
$(BUILD):
	mkdir -p $@
$(BUILD)/transport.o: src/transport.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/etna2d.o: ../m0/src/etna2d.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/reference.o: ../m0/src/reference.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/mock.o: ../m0/tests/mock.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/%.o: tests/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/%.o: src/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-transport-host: $(COMMON) $(BUILD)/mock.o $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
# Compile-only offline. NEVER execute the device runner from a build/check rule.
device: $(BUILD)/le2d-ram-device
$(BUILD)/le2d-ram-device: $(COMMON) $(BUILD)/linux_backend.o $(BUILD)/device_main.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 tests/check_host.py $(BUILD)/le2d-transport-host
clean:
	rm -f $(BUILD)/*.o $(BUILD)/le2d-transport-host $(BUILD)/le2d-ram-device
