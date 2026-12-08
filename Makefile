CC ?= cc
PYTHON ?= python3
GCOVR ?= gcovr
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -Iinclude
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
TEST_COVERAGE_FLAGS ?= --coverage
GCOVR_FLAGS ?= --html-details --output gcovr
LDLIBS += -pthread

TARGET := build/uci_server
SOURCES := src/uci_server.c src/negamax.c src/opening_book.c
MOVE_HELPERS := helpers/moves_preamble.py helpers/knight_moves.py helpers/bishop_moves.py helpers/rook_moves.py helpers/queen_moves.py helpers/moves_postamble.py
TEST_TARGETS := build/test_negamax build/test_uci_server
BENCHMARK := build/benchmark

.PHONY: all clean test benchmark install-hooks tournament reference FORCE

all: $(TARGET) build/opening_book.txt

include/moves.h: $(MOVE_HELPERS)
	@set -e; tmp="$@.tmp"; trap 'rm -f "$$tmp"' EXIT; \
	{ \
		for helper in $(MOVE_HELPERS); do \
			$(PYTHON) "$$helper"; \
		done; \
	} > "$$tmp"; \
	mv "$$tmp" "$@"; \
	trap - EXIT

$(TARGET): $(SOURCES) include/chess_types.h include/negamax.h include/moves.h include/opening_book.h build/opening_book.txt
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(SOURCES) $(LDLIBS)

build/opening_book.txt: src/opening_book.txt
	mkdir -p build
	cp $< $@

build/test_negamax: FORCE Makefile tests/test_negamax.c src/negamax.c include/chess_types.h include/negamax.h include/moves.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(TEST_COVERAGE_FLAGS) $(LDFLAGS) -o $@ tests/test_negamax.c $(LDLIBS)

build/test_uci_server: FORCE Makefile tests/test_uci_server.c src/uci_server.c src/opening_book.c src/opening_book.txt include/chess_types.h include/negamax.h include/opening_book.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(TEST_COVERAGE_FLAGS) $(LDFLAGS) -o $@ tests/test_uci_server.c src/opening_book.c $(LDLIBS)

$(BENCHMARK): src/benchmark.c src/negamax.c include/chess_types.h include/negamax.h include/moves.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ src/benchmark.c src/negamax.c $(LDLIBS)

test: $(TEST_TARGETS)
	./build/test_negamax
	./build/test_uci_server
	mkdir -p gcovr
	$(GCOVR) $(GCOVR_FLAGS)    

benchmark: $(BENCHMARK) benchmarks/benchmark.positions
	./$(BENCHMARK) $(DEPTH) $(POSITIONS)

install-hooks:
	git config --local core.hooksPath .githooks

tournament:
	ROUNDS=$(ROUNDS) NODES=$(NODES) DEPTH=$(DEPTH) \
		TIMECONTROL="$(TIMECONTROL)" CUTECHESS_CLI="$(CUTECHESS_CLI)" \
		./scripts/run_tournament.sh

reference:
	ROUNDS=$(ROUNDS) TIMECONTROL="$(TIMECONTROL)" \
		REFERENCE_ELO=$(REFERENCE_ELO) STOCKFISH="$(STOCKFISH)" \
		CUTECHESS_CLI="$(CUTECHESS_CLI)" \
		./scripts/run_tournament.sh reference

DEPTH ?= 6
POSITIONS ?= benchmarks/benchmark.positions
ROUNDS ?= 500
NODES ?= 1500000
TIMECONTROL ?= 40/10
REFERENCE_ELO ?= 1550
STOCKFISH ?= bin/stockfish
CUTECHESS_CLI ?= /cutechess/build/cutechess-cli

clean:
	rm -f $(TEST_TARGETS) $(BENCHMARK) build/opening_book.txt build/*.gcda build/*.gcno gcovr/*

realclean:
	rm -f $(TARGET) $(TEST_TARGETS) $(BENCHMARK) build/opening_book.txt build/*.gcda build/*.gcno gcovr/*

FORCE:
