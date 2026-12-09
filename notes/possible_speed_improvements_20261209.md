# Performance Profile Findings — 2026-12-09

## Profile Context

Findings are from the new [`perf.data`](../perf.data) profile. It was captured
on an AMD Ryzen 7 7700X for about 149.8 seconds and contains approximately
148K `cpu/cycles/P` samples, with no lost samples. The recorded executable
build ID matches the local `build/benchmark`, so the user-space samples can be
resolved to symbols. Kernel symbols were unavailable because of host address
restrictions.

The percentages below are approximate **self-sample** shares from the flat
profile. They are not inclusive call-tree costs and should not be summed as
though they were separate end-to-end costs. Compiler-generated names such as
`negamax.isra.0` refer to the corresponding source functions.

## Hotspots

| Function | Self samples |
| --- | ---: |
| [`negamax()`](../src/negamax.c#L1099) | 21.66% |
| [`set_piece()`](../src/negamax.c#L88) | 18.04% |
| [`order_moves()`](../src/negamax.c#L1064) | 15.36% |
| [`make_move()`](../src/negamax.c#L679) | 10.52% |
| [`is_square_attacked_direct()`](../src/negamax.c#L308) | 10.48% |
| [`generate_pseudo_legal_moves()`](../src/negamax.c#L624) | 6.99% |
| [`generate_sliding_ray_moves()`](../src/negamax.c#L519) | 5.73% |
| [`add_castling_move()`](../src/negamax.c#L382) | 4.24% |
| [`unmake_move()`](../src/negamax.c#L770) | 2.85% |
| `change_eval_piece()` | 2.48% |

## Implemented Experiment: Constant-Time Piece-List Updates

`Board` now stores each occupied square's slot in its piece list. Adding a
piece appends it; removing a piece swaps in the last list entry and updates
that entry's slot. This replaces sorted insertion and scan-and-shift removal.
The list is now intentionally unordered, and the board-consistency tests
validate its membership and square-to-slot index rather than sorted order.

Three depth-6 benchmark pairs over the same 32 positions returned the same best
move for every position. Median throughput rose from 8.82M to 9.55M nodes/s
(about 8.4%), but the new list order changed search pruning: median nodes rose
from 27.12M to 32.99M, and median fixed-depth elapsed time increased from
3,077.8 ms to 3,453.6 ms (about 12.2%). Aggregate NPS increased, but the
changed node mix means this does not isolate the update-path cost. The
experiment did **not** improve fixed-depth completion time; treat the result as
a search-order tradeoff, not an unqualified end-to-end speedup.

## Recommendations

1. **Piece-list update optimization is implemented, but needs follow-up for
   fixed-depth speed.** The square-to-slot index and swap-removal eliminate the
   linear list update work, but changed iteration order increased the tested
   search's node count enough to outweigh higher node throughput. If fixed-depth
   elapsed time is the target, benchmark per-piece bitboards iterated in
   ascending-square order to preserve move-generation order, or compare
   fixed-node runs. Keep the consistency, special-move, perft, and best-move
   checks when evaluating alternatives.

2. **Reduce move-ordering work.** `order_moves()` accounts for 15.36% of
   samples and currently scores every move then insertion-sorts the entire
   list. Try ordering the PV move and captures first while leaving quiet moves
   unsorted, or selecting the next-best move lazily as the search consumes
   moves. This may avoid sorting moves skipped by alpha-beta cutoffs. Compare
   node counts as well as elapsed time and best moves, since changed ordering
   can alter pruning.

3. **Investigate search-level reuse.** `negamax()` has the largest individual
   self share (21.66%). A transposition table with a stored best move could
   avoid repeated subtree work and also improve move ordering. Treat this as a
   larger algorithmic change: use position keys and depth/bound-aware entries,
   normalize mate scores, and verify against the existing search and perft
   tests. Benchmark both nodes and throughput; a lower node count is not by
   itself proof of a faster implementation.

4. **Profile the remaining move-application and legality costs.**
   `make_move()` is 10.52%, while `is_square_attacked_direct()` is still
   10.48% despite the earlier bitboard attack-check optimization. Inspect the
   ordinary move path for redundant board/cache updates before specializing
   it; preserve correct handling of captures, promotions, en passant, and
   castling. The attack checker remains worth tuning, but the prior optimization
   is already in place, so benchmark any further change against the complete
   search rather than assuming another isolated win will translate.

5. **Defer ray generation and castling micro-optimizations until higher-cost
   work is measured.** Sliding-ray generation contributes 5.73%, and
   `add_castling_move()` contributes 4.24%. If they remain prominent after
   board updates and ordering are improved, measure whether fewer repeated
   ray/attack queries or occupancy-to-attack lookup tables pay for their extra
   complexity.

For each experiment, use the same positions, compiler flags, and search
limits; alternate baseline and candidate runs, and record nodes, best moves,
and elapsed time. This profile updates the December 7 recommendation: board
updates and move ordering are now the clearest local optimization targets,
while attack checking remains material but is no longer the dominant cost.
