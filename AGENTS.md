# ChessC agent instructions

## Project

ChessC is a UCI-compatible chess engine written in C11. It is developed
primarily in the repository's Ubuntu dev container with GCC. The main
components are move generation and negamax search in `src/negamax.c`, UCI
handling and thread control in `src/uci_server.c`, and opening-book handling in
`src/opening_book.c`.

Read `Readme.md`, `Makefile`, and nearby source and test files before changing
behavior. Preserve existing public APIs and UCI behavior unless a change is
explicitly requested.

## C implementation rules

- Use the repository's C11/POSIX build style and existing types in
  `include/chess_types.h`; avoid introducing a separate coding style.
- Preserve the existing warning build: `-std=c11 -Wall -Wextra -Wpedantic`.
- Prefer existing helpers for board access, moves, hashing, and state updates.
- Add no allocation or locking to hot search/move-generation paths unless the
  change requires it and profiling supports it.
- Treat integer widths, shifts, signed overflow, pointer aliasing, and
  out-of-bounds array access as correctness hazards. Prefer fixed-width types
  where they represent protocol or board values.
- Every allocation and return path must have clear ownership and cleanup.
- Validate UCI commands and FEN input rather than relying only on assertions.
  Use assertions for internal invariants, not for malformed external input.
- Document non-obvious bitboard, hash, search-bound, and state-restore logic.
- Comments should explain invariants and intent, not restate straightforward
  C statements.

## Chess correctness invariants

- Board representation, side-to-move, castling rights, en-passant state, and
  halfmove and fullmove counters must remain synchronized.
- Make and unmake must restore every piece and search-state field completely.
  Review transposition-table keys and repetition state whenever move-state
  code changes.
- Move generation must not leave the side-to-move king in check and must
  handle pins, discovered checks, captures, promotions, castling, and
  en-passant accurately.
- Castling and en-passant require the existing rights and complete precondition
  checks. Never infer state from a move alone.
- Zobrist hashes or other cache keys must update on every move and be restored
  exactly on unmake.
- Transposition-table entries must verify the key and use the engine's depth,
  bound, and age rules consistently.
- Checkmate, stalemate, repetitions, fifty-move and seventy-five-move rules,
  and insufficient-material handling must not depend on a move list existing
  outside normal search state.
- Search limits, stop behavior, and UCI reporting must remain deterministic
  enough to test.

## Tests

- Run `make test` after source or test changes.
- Run `make benchmark` only for performance changes. It is not a correctness
  substitute.
- Add focused tests to `tests/test_negamax.c` for move generation, board state,
  search, and negamax behavior. Add UCI and opening-book tests to
  `tests/test_uci_server.c`.
- Every bug fix must include a regression test that fails without the fix.
- Cover normal, boundary, malformed-input, and state-restore cases. For chess
  logic, include:
  - initial-position and published perft positions;
  - en-passant, promotions, and pawn double moves;
  - castling through or from check;
  - pinned pieces and discovered attacks;
  - checkmate and stalemate;
  - repetition and fifty-move boundaries;
  - malformed or ambiguous FEN and UCI input.
- Keep tests deterministic and independent. Any random test must use a fixed
  seed and report failing seeds for reproducibility.
- For move-generation or state changes, verify node counts and state invariants
  across make/unmake.
- Run AddressSanitizer and UndefinedBehaviorSanitizer builds when a memory or
  undefined-behavior concern exists.
- Do not weaken coverage thresholds or existing assertions to make a change
  pass.

## Documentation

- Update `Readme.md` for build, test, UCI, or source-layout changes.
- Document public functions with purpose, parameters, ownership, side effects,
  units, and error behavior.
- Document board-state and search invariants near the structures or functions
  that enforce them.
- Keep protocol examples and command names accurate.
- Update generated documentation only through the repository's established
  workflow; never edit generated HTML as a source change.

## Workflow

1. Inspect the relevant source, headers, existing tests, and build targets.
2. Identify the chess and C invariant involved.
3. Add or adjust focused tests first.
4. Implement the smallest root-cause fix or feature.
5. Run `make test` and address every failure.
6. Run a sanitizer or performance comparison when the change warrants it.
7. Review the final diff for unrelated changes and report any unverified risk.

## Completion standard

Do not claim correctness that has not been established by tests or an
independent oracle. If a residual risk remains, state it precisely.
