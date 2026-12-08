# Architecture

ChessC is a small UCI chess engine written in C11. The executable runs a
stdin/stdout protocol loop in the main thread, with a search worker and an
optional deadline timer. The Makefile also builds separate test and benchmark
executables.

## System overview

```mermaid
flowchart LR
    GUI[Chess GUI or UCI client] -->|UCI commands| Server[UCI server<br>src/uci_server.c]
    Server -->|position and limits| Search[Negamax engine<br>src/negamax.c]
    Server -->|move history| Book[Opening book<br>src/opening_book.c]
    Book -->|matching move| Server
    Search -->|info and bestmove| Server
    Server -->|UCI responses| GUI

    Types[Shared types<br>include/chess_types.h] -.-> Server
    Types -.-> Search
    Types -.-> Book
```

## Source components

- `src/uci_server.c` implements UCI input and output, engine runtime state,
  opening-book startup options, search-limit parsing, and thread coordination.
- `src/negamax.c` implements board representation, FEN and move-history
  handling, move generation, evaluation, and iterative-deepening negamax
  search.
- `src/opening_book.c` loads and validates the opening-book file, resolves its
  default location beside the executable, parses command-line arguments, and
  matches the current move prefix.
- `include/chess_types.h` defines shared board, move, game, search-limit,
  runtime, and search-context structures.
- `include/negamax.h` and `include/opening_book.h` expose the search and
  opening-book APIs.
- `tests/` contains search and UCI/server tests. `src/benchmark.c` provides
  fixed-depth benchmark entry points.

## UCI lifecycle

```mermaid
sequenceDiagram
    participant Client as UCI client
    participant Server as Main thread
    participant Timer as Deadline timer
    participant Search as Search worker

    Client->>Server: uci
    Server-->>Client: id / OwnBook option / uciok
    Client->>Server: isready
    Server-->>Client: readyok
    Client->>Server: ucinewgame or position
    Server->>Server: Update GameState
    Client->>Server: go with search limits
    Server->>Server: Wait for prior search and check book

    alt OwnBook enabled and a move matches
        Server-->>Client: info string opening book
        Server-->>Client: bestmove
    else Search required
        Server->>Timer: Start timer
        Server->>Search: Start worker
        Search-->>Server: Iterative search and info lines
        Client->>Server: stop (optional)
        Server->>Search: Set atomic stop flag
        Timer->>Search: Set atomic stop flag at deadline
        Search-->>Client: bestmove
    end
```

The main thread reads and dispatches commands serially. `position` stores
either a start-position flag or a FEN and the following UCI moves in
`GameState`. The side to move is inferred from the FEN and move count when a
search starts. `go` parses depth, node, and time limits. `stop` sets an atomic
stop flag, and `quit` signals shutdown and waits for worker threads.

The default opening book is enabled and loaded at startup. A book move is
returned only when the position uses `startpos` and its recorded move prefix
matches a book line; the book does not resolve FEN-backed positions. The server
reports whether the position is in the book before either returning a book move
or starting a search.

## Threading and synchronization

`EngineRuntime` combines the game state, limits, thread handles, deadline, and
synchronization primitives:

- A mutex protects runtime state and game/limit snapshots.
- A condition variable coordinates timer waits, worker completion, and
  shutdown.
- An atomic boolean provides the search-cancellation signal to both the timer
  and search code.
- The search worker copies `GameState` and `SearchLimits` before searching, so
  it does not read mutable main-thread state during the search.
- The timer waits until the calculated deadline, then sets the stop flag.
- `wait_for_search_done` waits for the worker and joins the timer and search
  threads before a new search, game reset, or shutdown.

A book hit starts neither worker. It is returned immediately.

## Search pipeline

```mermaid
flowchart TD
    Input[GameState and SearchLimits] --> Board[Create Board from FEN or START_FEN]
    Board --> History[Replay recorded UCI moves]
    History --> Fallback[Find a legal fallback move]
    Fallback --> Iteration[Iterative deepening]
    Iteration --> Root[Generate pseudo-legal root moves]
    Root --> Order[Prioritize prior best move and captures]
    Order --> Legality[Make move and reject self-check]
    Legality --> Negamax[Alpha-beta negamax]
    Negamax --> Complete[Complete or abort iteration]
    Complete --> Output[Report completed depth and bestmove]
```

`search_best_move_with_metrics` creates an internal `Board` from `START_FEN`
or the supplied FEN, then replays the recorded moves. It finds a legal
fallback move before searching so a stop during the first iteration can still
return a move. Iterative deepening searches from depth 1 through the requested
depth, or the default maximum depth of 64. Each root iteration orders
pseudo-legal moves using the previous best move and a capture score, rejects
moves that leave the moving king in check, and explores the rest with negamax
and alpha-beta pruning. At the depth limit, leaves use a side-to-move
material/positional evaluation. Checkmate and stalemate are recognized when a
position has no legal moves.

Only a completed iteration replaces the current best move. The stop flag and
node limit can abort an iteration; a node-limited search stops after the
configured number of visited nodes. When enabled, each completed iteration
prints UCI `info` with depth, centipawn score, nodes, time, NPS, and the current
best move as `pv`.

## Board representation

The board uses a hybrid representation. Its rank-major `sq[64]` array retains
constant-time piece lookup; sorted per-side/per-piece square lists let move
generation visit only pieces of the side to move. Two 64-bit occupancy maps
identify friendly pieces, enemy pieces, and blockers. King locations are
cached separately, and the evaluation cache retains material, positional
score, and piece counts.

Each side also has a lazily calculated 64-bit attacked-square map. Castling
checks use these cached maps; ordinary king-safety checks use a direct attack
query. Piece updates invalidate both maps. A moved-piece bitmap tracks which
currently occupied squares contain pieces that have moved.

`make_move` updates the square array, piece lists, occupancy maps, king
locations, evaluation cache, castling rights, en-passant square, and moved
bitmap together. `unmake_move` restores the previous state, including cached
attack data. Move generation handles pawns, knight jumps, sliding pieces,
king moves, castling, promotion, and en passant. Legality is checked by making
each candidate and testing whether the moving side's king is attacked.
Representation details are described in
[`toward_bitmaps.md`](../notes/toward_bitmaps.md).

## Time and search limits

`SearchLimits` supports `depth`, `nodes`, `movetime`, `wtime`, `btime`, `winc`,
`binc`, and `infinite`.

The server derives a monotonic-clock deadline as follows:

- `movetime` reserves 5 ms when the requested time is greater than 5 ms;
  shorter values are used as-is.
- Clock and increment controls use one twenty-fifth of remaining time plus
  three quarters of increment, capped at half the remaining clock and with a
  10 ms minimum.
- `depth` and `nodes` do not create a wall-clock deadline through this path.
- `infinite` disables a wall-clock deadline; search continues until stopped or
  otherwise cancelled.

When no depth is supplied, iterative deepening continues toward depth 64,
unless another limit or cancellation stops it.

## Opening book

The opening-book parser reads text lines with optional names before a colon.
Each entry contains UCI coordinate moves. Lines are validated at startup and
the process exits if the file is missing or malformed.

The default path is resolved beside the executable.
`--openingbook PATH` and `--openingbook=PATH` override it. Matching compares
the recorded move history from the beginning of each book line; it does not
apply moves to a FEN-backed position.

## Build and validation boundaries

The Makefile builds the UCI executable from `src/uci_server.c`,
`src/negamax.c`, and `src/opening_book.c`. It copies
`src/opening_book.txt` to `build/opening_book.txt`, so the executable can find
the default book beside itself.

Separate targets build `test_negamax`, `test_uci_server`, and `benchmark`.
`make test` runs both test binaries. The benchmark and test targets link the
engine/server modules they need rather than using a shared library or service
boundary.
