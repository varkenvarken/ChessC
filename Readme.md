

# ChessC

[![Tests](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml/badge.svg)](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml)
[![Coverage](coverage.svg)](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml)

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

The test binaries are built with coverage instrumentation; running `make test`
produces compiler coverage data in `build/`. The `uci_server` executable is
built without coverage instrumentation. The coverage shield reports line
coverage for files in `src/` only, excluding test files and system headers; the
push workflow refreshes it on the default branch.

## Run

Start the engine directly. `make` copies `src/opening_book.txt` next to the
executable as `build/opening_book.txt`, so the default book is found regardless
of the working directory:

```sh
./build/uci_server
```

Pass `--openingbook PATH` (or `--openingbook=PATH`) to load a different book.
Each non-empty line contains an opening name, a colon, and its moves in UCI
coordinate notation, for example `Italian Game: e2e4 e7e5 g1f3`. The server
loads and validates the book at startup. The UCI `OwnBook` check option is
enabled by default; set it to `false` to disable book moves. `info string`
reports whether each `go` command is using the book.

It reads UCI commands from standard input and writes responses to standard
output. For example:

```text
uci
isready
position startpos
go depth 4
```

Supported search limits include `depth`, `nodes`, `movetime`, `wtime`, `btime`,
`winc`, `binc`, and `infinite`. Send `stop` to stop an active search and `quit`
to exit.

## Source layout

- `src/uci_server.c` contains UCI parsing, engine runtime state, and timer and
  search thread management.
- `src/opening_book.c` loads opening lines, resolves the default book path, and
  finds matching book moves.
- `src/negamax.c` contains board and move helpers plus the iterative-deepening
  negamax search.
- `include/chess_types.h` defines shared engine data structures and constants.
- `include/negamax.h` declares the search interface used by the UCI server.
- `include/opening_book.h` declares the opening-book interface.
- `toward_bitmaps.md` describes the hybrid square-list and bitmap board
  representation used by the search engine.

## Performance tests

Run the fixed-depth benchmark with `make benchmark` (or set `DEPTH` and
`POSITIONS` to override its defaults). It prints its report to standard output
and saves the same report in `benchmarks/` with the run timestamp, current
commit, and overall average nodes per second in the filename.

## Executable history and tournaments

Run `make install-hooks` once to enable the repository's post-commit hook. When
a commit changes `build/uci_server`, the hook archives that committed
executable in `history/` using the commit timestamp and short hash. Git does
not make the final commit hash available before the commit, so the archive is
created immediately after that commit and is not included in it.

Run `make tournament` to play the two most recent executable archives against
each other using `tournament/UHO_4060_v4.epd` and Cutechess. It runs node-
limited, depth-limited, and time-controlled tournaments with the same opening
random seed. The default is 500 rounds; use `make tournament ROUNDS=2` for a
short test. Cutechess writes each PGN to `tournaments/` and appends the
timestamp, tournament type, Elo difference/error, limit, and win/loss/draw
counts to `tournaments/results.csv`.

Run `make reference` to compare Stockfish, limited to 1550 Elo by default,
against the latest archived ChessC executable using the same time control.
Override the Stockfish limit with `make reference REFERENCE_ELO=1800`.

For profiling:

use `sudo sysctl -w kernel.perf_event_paranoid=1` **outside** of the container
before running scripts/profile.sh