CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
COMMON = $(BUILD)/geometry.o $(BUILD)/execute.o $(BUILD)/transport.o $(BUILD)/rotate_owned.o $(BUILD)/foreign_v4l2.o $(BUILD)/result_json.o $(BUILD)/etna2d.o $(BUILD)/reference.o $(BUILD)/abi.o
HEADERS = csc.h golden.h ../include/le2d_transport.h ../../m0/include/lumenos_etna2d.h
.PHONY: all check device
all: $(BUILD)/le2d-csc-prediction-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/%.o: ../src/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: ../tests/abi.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/etna2d.o: ../../m0/src/etna2d.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/reference.o: ../../m0/src/reference.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-csc-prediction-host: $(COMMON) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
# Compile/link only. Never run this target in build/check rules, even help.
device: $(BUILD)/le2d-csc-prediction-device
$(BUILD)/le2d-csc-prediction-device: $(COMMON) $(BUILD)/linux.o $(BUILD)/device.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-csc-prediction-host
