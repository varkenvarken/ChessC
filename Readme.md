

# ChessC

[![Tests](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml/badge.svg)](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml)

ChessC is a small UCI-compatible chess engine written in C. The UCI server
handles protocol input and threaded search control, while the move generation
and iterative-deepening negamax search are implemented separately.

## Build

Build the engine with the system C compiler and POSIX threads:

```sh
make
```

The executable is created at `build/uci_server`. To remove that generated
executable:

```sh
make clean
```

## Tests

Run the test suite with:

```sh
make test
```

## Run

Start the engine directly:

```sh
./build/uci_server
```

It reads UCI commands from standard input and writes responses to standard
output. For example:

```text
uci
isready
position startpos
go depth 4
```

Supported search limits include `depth`, `movetime`, `wtime`, `btime`, `winc`,
`binc`, and `infinite`. Send `stop` to stop an active search and `quit` to exit.

## Source layout

- `src/uci_server.c` contains UCI parsing, engine runtime state, and timer and
  search thread management.
- `src/negamax.c` contains board and move helpers plus the iterative-deepening
  negamax search.
- `include/chess_types.h` defines shared engine data structures and constants.
- `include/negamax.h` declares the search interface used by the UCI server.
