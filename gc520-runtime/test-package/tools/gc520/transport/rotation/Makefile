CC ?= cc
BUILD ?= build
CPPFLAGS += -I. -I../../m0/include
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
.PHONY: all check clean
all: $(BUILD)/le2d-rotation-host
$(BUILD):
	mkdir -p $@
$(BUILD)/le2d-rotation-host: rotation.c rotation.h host.c ../../m0/include/lumenos_etna2d.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) rotation.c host.c $(LDFLAGS) -o $@
check: all
	python3 check_host.py $(BUILD)/le2d-rotation-host
# There is deliberately no device target or rotation selector registration.
clean:
	rm -f $(BUILD)/le2d-rotation-host
