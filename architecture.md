# Architecture

ChessC is a small UCI chess engine written in C11. The executable is a single process with a stdin/stdout protocol loop, a search worker thread, and an optional timer thread. A build-time Makefile also produces separate test and benchmark executables.

## System overview

```mermaid
flowchart LR
    GUI[Chess GUI or UCI client] -->|UCI commands| Server[UCI server<br/>src/uci_server.c]
    Server -->|position and limits| Search[Negamax engine<br/>src/negamax.c]
    Server -->|current move history| Book[Opening book<br/>src/opening_book.c]
    Book -->|opening line| Server
    Search -->|info and bestmove| Server
    Server -->|UCI responses| GUI

    Types[Shared types<br/>include/chess_types.h] -. used by .-> Server
    Types -. used by .-> Search
    Types -. used by .-> Book
```

## Source components

- `src/uci_server.c` implements the UCI command loop, engine state, opening-book startup options, search limits, and thread coordination.
- `src/negamax.c` reconstructs a board from FEN or `startpos`, applies move history, generates and validates moves, evaluates positions, and runs the search.
- `src/opening_book.c` loads and validates the opening-book file, resolves its default location beside the executable, parses command-line arguments, and matches the current move prefix.
- `include/chess_types.h` contains shared board, move, game, search-limit, runtime, and search-context structures.
- `include/negamax.h` and `include/opening_book.h` expose the engine and book APIs.
- `tests/` verifies search behavior and UCI/server behavior. `src/benchmark.c` provides benchmark entry points for fixed-depth searches.

## UCI lifecycle

```mermaid
sequenceDiagram
    participant Client
    participant Server as UCI server
    participant Timer
    participant Search as Search thread

    Client->>Server: uci
    Server-->>Client: id / option / uciok
    Client->>Server: isready
    Server-->>Client: readyok
    Client->>Server: ucinewgame or position
    Server->>Server: Update GameState
    Client->>Server: go depth|movetime|time controls|infinite
    Server->>Server: Parse limits and stop prior search

    alt OwnBook has a matching move
        Server-->>Client: info string opening book
        Server-->>Client: bestmove <book move>
    else Search required
        Server->>Timer: Start deadline timer
        Server->>Search: Start search copy
        Search-->>Server: Incremental info lines
        par Deadline or stop
            Timer->>Server: Set stop flag
        and Search completion
            Search->>Server: Set stop flag and publish bestmove
        end
        Server-->>Client: bestmove <move>
    end
```

The main thread reads and dispatches commands serially. `position` stores either a start-position flag or a FEN plus the moves following it in `GameState`. `go` parses depth and time limits and starts search work. `stop` sets an atomic stop flag, and `quit` marks the runtime for shutdown and waits for worker threads.

Before starting a normal search, `go` checks `OwnBook`. The default book is enabled and is loaded at startup. A book move is returned only when the position uses `startpos` and the recorded move prefix exactly matches a line in the book. The server reports whether the position came from the book or not.

## Threading and synchronization

`EngineRuntime` combines the shared game state, limits, thread handles, deadline, and synchronization primitives:

- A mutex protects runtime state and game/limit snapshots.
- A condition variable coordinates thread completion and shutdown.
- An atomic boolean provides the search cancellation signal to both timer and engine code.
- The search thread copies `GameState` and `SearchLimits` before work begins, so it does not read mutable main-thread state while searching.
- The timer thread waits on the condition variable until the calculated deadline is reached, then sets the stop flag.
- `wait_for_search_done` joins worker threads and is used before a new game, a later search, or shutdown.

A book hit does not start search or timer threads. It is emitted immediately after an informational line.

## Search pipeline

```mermaid
flowchart TD
    Input[GameState and SearchLimits] --> Board[Parse FEN or START_FEN]
    Board --> History[Replay UCI moves]
    History --> Fallback[Find a legal fallback move]
    Fallback --> Iteration[Iterative deepening]
    Iteration --> Root[Generate pseudo-legal root moves]
    Root --> Order[Prioritize PV, captures]
    Order --> Legality[Make move and reject self-check]
    Legality --> Negamax[Alpha-beta negamax]
    Negamax --> Complete[Complete or stop iteration]
    Complete --> Output[Print info and bestmove]
```

The search is organized as follows:

1. `search_best_move_with_metrics` creates an internal `Board` from `START_FEN` or the supplied FEN and replays recorded UCI moves.
2. It finds a legal fallback move so the engine can always provide a move unless no legal move exists.
3. It performs iterative deepening from depth 1 up to the requested depth or a default maximum depth of 64.
4. At the root, pseudo-legal moves are ordered using the previous principal variation and a capture score.
5. Moves that leave the moving king in check are removed.
6. Remaining moves are explored with negamax and alpha-beta pruning.
7. Terminal positions return mate or draw scores, while leaf nodes use a side-to-move material evaluation.
8. Each completed depth updates the best move and prints UCI `info` containing depth, score, nodes, time, NPS, and principal move.

A cancellation check occurs immediately and periodically inside the negamax traversal. Search can therefore retain only a completed depth's move if `stop` or the timer interrupts a deeper iteration.

## Board representation

The board uses a hybrid representation. Its rank-major `sq[64]` array retains
constant-time piece lookup; sorted per-side/per-piece square lists let move
generation visit only pieces of the side to move. Two 64-bit occupancy maps
identify friendly pieces, enemy pieces, and blockers. King locations are
cached separately, and the per-piece evaluation cache retains material,
positional score, and piece counts.

Each side also has an independently and lazily calculated 64-bit
attacked-square map. Piece updates invalidate both caches; king-safety and
castling checks reuse the requested side's map until the next board change. A
moved-piece bitmap tracks which currently occupied squares contain pieces that
have moved.

`make_move` updates the square array, piece lists, occupancy maps, king
locations, evaluation cache, castling rights, en-passant square, and moved
bitmap together. `unmake_move` restores the previous state, including cached
attack data. Move generation handles pawns, knight jumps, sliding pieces,
king moves, castling, promotion, and en passant. Legality is checked by making
each candidate and testing whether the moving side's king is attacked.
Representation details are described in [toward_bitmaps.md](./toward_bitmaps.md).

## Time and search limits

`SearchLimits` supports `depth`, `movetime`, `wtime`, `btime`, `winc`, `binc`, and `infinite`.

The server derives a monotonic-clock deadline as follows:

- `movetime` reserves 5 ms and otherwise uses the supplied move time as the budget.
- Clock and increment controls use a small fraction of remaining time plus three quarters of increment, capped at half the remaining clock and with a 10 ms minimum.
- `depth` and `infinite` do not create a wall-clock deadline through this path.
- Infinite search continues until `stop` or another cancellation signal.

The search itself uses a depth limit when one is supplied; otherwise it iterates toward depth 64.

## Opening book

The opening-book parser reads text lines with optional names before a colon. Each entry contains UCI coordinate moves. Lines are validated at startup and the process exits if the file is missing or malformed.

The default path resolution first looks beside the resolved executable. `--openingbook PATH` and `--openingbook=PATH` replace that default. Matching compares the recorded move history from the beginning of each book line; it does not apply the moves to a FEN-backed position.

## Build and validation boundaries

The Makefile builds the UCI executable from:

- `src/uci_server.c`
- `src/negamax.c`
- `src/opening_book.c`

It copies `src/opening_book.txt` to `build/opening_book.txt`, so the executable can find the default book relative to itself.

Separate targets build `test_negamax`, `test_uci_server`, and `benchmark`. `make test` executes both test binaries. The benchmark executable and test targets link the relevant engine and server modules rather than using a large shared library or service boundary.
