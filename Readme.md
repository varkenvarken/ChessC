# ChessC

<img src="docs/logo.svg" alt="ChessC logo" width="25%">

[![Tests](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml/badge.svg)](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml)
[![Coverage](coverage.svg)](https://github.com/varkenvarken/ChessC/actions/workflows/tests.yml)

ChessC is a small UCI-compatible chess engine written in C. The UCI server
handles protocol input and threaded search control, while the move generation
and iterative-deepening negamax search are implemented separately.

## Goals

This project is is my attempt at LLM assisted C development. 

The idea is to farm out as many chores to an LLM while keeping my own focus on the interesting bits of the design, like the evaluation function and move generation.

A subgoal is to actually develop a moderately decent chess engine, just for the fun of it, because I don't aspire to beat Stockfish anytime soon :smile:

Even though this is a small project, the things an LLM can really help with are creating and maintaining a good test framework, providing some documentation, creating GitHub actions, and keeping things tidy. Also, it is a great source of information if you want to try things out, which is super useful because although I am proficient in C, I don know every library that exists in the world, nor do I like typing in long precomputed tables :stuck_out_tongue_winking_eye: 

### Stages

 - [x] Research about chess engines. The [Chess Programming Wiki](https://chessprogramming.org/) is an excellent starting point. I created a small [Python implementation](https://github.com/varkenvarken/Chess) to get a feel for the subject matter.
 - [x] Baseline implementation, with test framework and benchmarking
 - [ ] Some experiments with LLM assisted documentation, cleanup and code improvements
 - [ ] Improving the engine, in particular the static evaluation function 

Obviously I might get back to some of the older stages as new insights may prompt me (pun intended) to revisit some of those topics.

## Additional information

Some additional information is provided on [the website of this repo](https://varkenvarken.github.io/ChessC/).

## Dev container

The development environment is a a dev container that I use in Visual Studio code. It is basically Ubuntu 26.04 with cmake/gcc and some python packages (because I am more comfortable writing Python scripts than bash scripts)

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

Note that this is all tested inside a Ubuntu based dev container, so for me the "system C compiler" is GCC and I did not test other compilers, nor do I intend to do so.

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

If you want to check the automated coverage information after running the test,
open `gcovr/coverage_details.html`. It has line-by-line coverage information.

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

The server can be used with any chess GUI that supports configuring your own engine, I use [Cute Chess](https://github.com/cutechess/cutechess), the command line version of which I also use to run tournaments against [Stockfish](https://github.com/official-stockfish/Stockfish) to determine the relative strength of my engine.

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

### For profiling:

I don't like to give a container too much privileges so when I want to create a new set of profile data with `scripts/profile.sh` I go **outside** my dev container and  
use `sudo sysctl -w kernel.perf_event_paranoid=1` first before running `scripts/profile.sh`

