CC ?= cc
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -Iinclude
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += -pthread

TARGET := build/uci_server
SOURCES := src/uci_server.c src/negamax.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES) include/chess_types.h include/negamax.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(SOURCES) $(LDLIBS)

clean:
	rm -f $(TARGET)
