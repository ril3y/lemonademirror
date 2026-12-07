CC ?= cc
AR ?= ar
BUILD ?= build
CPPFLAGS += -Iinclude -Isrc -Itests
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes
LIB_OBJS = $(BUILD)/etna2d.o $(BUILD)/reference.o
TEST_OBJS = $(BUILD)/mock.o $(BUILD)/host_suite.o $(BUILD)/abi.o $(BUILD)/client.o

.PHONY: all check clean
all: $(BUILD)/liblumenos-etna2d.a $(BUILD)/le2d-host-check
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: src/%.c include/lumenos_etna2d.h src/internal.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/%.o: tests/%.c include/lumenos_etna2d.h tests/mock.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/liblumenos-etna2d.a: $(LIB_OBJS)
	$(AR) rcs $@ $^
$(BUILD)/le2d-host-check: $(TEST_OBJS) $(BUILD)/liblumenos-etna2d.a
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@
check: all
	python3 tests/check_host.py $(BUILD)/le2d-host-check
clean:
	rm -f $(BUILD)/*.o $(BUILD)/liblumenos-etna2d.a $(BUILD)/le2d-host-check
