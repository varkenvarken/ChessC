CC ?= cc
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -Iinclude
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += -pthread

TARGET := build/uci_server
SOURCES := src/uci_server.c src/negamax.c
TEST_TARGETS := build/test_negamax build/test_uci_server
BENCHMARK := build/benchmark

.PHONY: all clean test benchmark

all: $(TARGET)

$(TARGET): $(SOURCES) include/chess_types.h include/negamax.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(SOURCES) $(LDLIBS)

build/test_negamax: tests/test_negamax.c src/negamax.c include/chess_types.h include/negamax.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ tests/test_negamax.c $(LDLIBS)

build/test_uci_server: tests/test_uci_server.c src/uci_server.c include/chess_types.h include/negamax.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ tests/test_uci_server.c $(LDLIBS)

$(BENCHMARK): src/benchmark.c src/negamax.c include/chess_types.h include/negamax.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ src/benchmark.c src/negamax.c $(LDLIBS)

test: $(TEST_TARGETS)
	./build/test_negamax
	./build/test_uci_server

benchmark: $(BENCHMARK) benchmark.positions
	./$(BENCHMARK) $(DEPTH) $(POSITIONS)

DEPTH ?= 5
POSITIONS ?= benchmark.positions

clean:
	rm -f $(TARGET) $(TEST_TARGETS) $(BENCHMARK)
