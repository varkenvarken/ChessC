# ChessC project instructions

- Follow `AGENTS.md` as authoritative repository instructions.
- Inspect `Readme.md`, `Makefile`, nearby C headers, source files, and tests
  before editing.
- Preserve C11/POSIX compatibility and the existing build and naming conventions.
- Add or update tests for every behavior change. The standard verification
  command is `make test`.
- For move generation or negamax changes, also verify perft/node counts and
  make/unmake state restoration.
- For UCI or opening-book changes, test valid input, malformed input, and
  protocol behavior.
- Fix the root cause of test or sanitizer failures; do not hide or suppress
  them.
- Update `Readme.md` or source documentation when behavior or public interfaces
  change.
- Keep changes focused. Do not reformat unrelated code or alter performance
  behavior without an explicit reason.
- For search, evaluation, or benchmark changes, preserve deterministic behavior
  in tests and distinguish correctness verification from performance results.
- Explain any chess invariant or C safety concern that requires a non-obvious
  implementation.
