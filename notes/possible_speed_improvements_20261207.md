# Performance Profile Findings — 2026-12-07

## Profile Context

Findings are from [`perf.data`](../perf.data), captured on an AMD Ryzen 7 7700X
for about 18.6 seconds. The profile contains approximately 18K samples of
`cpu/cycles/P` and reports no lost samples. Its executable build ID matches the
local `build/benchmark`, allowing the sampled instruction offsets to be mapped
to source. Kernel symbols were unavailable because of host address restrictions;
the user-space benchmark samples were still resolvable.

The percentages below are approximate **self-sample** shares, grouped by the
resolved function. They are not inclusive call-tree percentages and should not
be summed as though they were separate end-to-end costs.

## Hotspots

| Function | Self samples |
| --- | ---: |
| [`is_square_attacked_direct()`](../src/negamax.c#L292) | 22.9% |
| [`order_moves()`](../src/negamax.c#L986) | 11.5% |
| [`make_move()`](../src/negamax.c#L647) | 10.1% |
| [`remove_piece_square()`](../src/negamax.c#L71) | 6.8% |
| [`set_piece()`](../src/negamax.c#L88) | 6.4% |
| [`generate_sliding_ray_moves()`](../src/negamax.c#L497) | 6.0% |
| [`add_piece_square()`](../src/negamax.c#L53) | 5.2% |
| [`change_eval_piece()`](../src/negamax.c#L906) | 4.1% |
| [`generate_pawn_moves()`](../src/negamax.c#L434) | 2.8% |
| [`unmake_move()`](../src/negamax.c#L737) | 2.8% |
| [`calculate_attacks()`](../src/negamax.c#L228) | 2.1% |

Move-list and board-update bookkeeping (`make_move`, `unmake_move`, piece-list
updates, and incremental evaluation) accounts for roughly 37% of the sampled
self time across these functions.

## Potential Improvements

1. **Optimize king-safety attack tests first.** `is_square_attacked_direct()`
   scans pawn and knight offsets and walks up to eight board-array rays. It is
   called while validating candidate moves, making it the largest hotspot.
   Experiment with using the generated ray masks and occupancy bitboards to
   locate each ray's nearest blocker, then check that piece's side and type.
   Precomputed pawn/knight attack masks could also replace coordinate checks.
   Compare against the current implementation with perft and the benchmark
   suite; avoid rebuilding the full attack map for every candidate without
   measuring it.

2. **Reduce move-ordering work.** `order_moves()` scores and insertion-sorts
   the full move list at each node. Try putting a valid PV move first, then
   ordering captures separately and leaving quiet moves unsorted, or selecting
   the next best move lazily so beta cutoffs avoid sorting moves never searched.
   Track both elapsed time and node count, since ordering changes can affect
   pruning.

3. **Reduce piece-list update costs.** `add_piece_square()` inserts in sorted
   order and `remove_piece_square()` scans and shifts entries. A square-to-list
   index plus swap removal/appending could make updates constant-time; per-type
   bitboards are another option. These approaches change piece iteration order
   (the current tests assert sorted lists), so validate board consistency,
   perft, and search results as well as speed.

4. **Revisit sliding-ray generation after the larger hotspots.** The shared
   bitboard ray walker still accounts for about 6% of self samples. Magic
   attack tables or another occupancy-to-attack lookup could reduce
   per-ray blocker and target-bit processing, but profile-guided benchmarks
   should decide whether the extra tables and complexity are worthwhile.

5. **Defer smaller hotspots.** Pawn generation, attack-map construction, and
   evaluation each account for substantially less time in this profile. They
   are lower priority until the larger costs are addressed.

For each experiment, use the same positions, compiler flags, and search limits;
run alternating benchmark pairs and record both nodes and elapsed time. The
profile identifies where time is spent, but does not guarantee that a local
micro-optimization improves full-search throughput.
