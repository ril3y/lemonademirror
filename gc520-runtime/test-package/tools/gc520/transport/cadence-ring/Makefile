CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../include -isystem ../vendor/uapi -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
OBJS = $(BUILD)/ring.o $(BUILD)/owner.o $(BUILD)/cleanup.o $(BUILD)/geometry.o $(BUILD)/panel.o $(BUILD)/panel-cleanup.o $(BUILD)/abi.o $(BUILD)/native-execute.o
.PHONY: all check abi
all: $(BUILD)/le2d-cadence-ring-host
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: %.c ring.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/owner.o: ../native-decoded/owner.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/cleanup.o: ../mxsfb/execute.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/geometry.o: ../decoded/geometry.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/panel.o: ../csc-panel/geometry.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/panel-cleanup.o: ../csc-panel/execute.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/abi.o: ../mxsfb/abi.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/le2d-cadence-ring-host: $(OBJS) $(BUILD)/host.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-cadence-ring-host "$(FIXTURE)"
abi: $(OBJS)
# No device target/runner exists in this offline foundation.

$(BUILD)/native-execute.o: ../native-decoded/execute.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
