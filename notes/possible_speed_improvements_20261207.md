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

These are from the baseline profile, before the attack-check optimization.

| Function | Self samples |
| --- | ---: |
| [`is_square_attacked_direct()`](../src/negamax.c#L292) | 22.9% |
| [`order_moves()`](../src/negamax.c#L977) | 11.5% |
| [`make_move()`](../src/negamax.c#L638) | 10.1% |
| [`remove_piece_square()`](../src/negamax.c#L71) | 6.8% |
| [`set_piece()`](../src/negamax.c#L88) | 6.4% |
| [`generate_sliding_ray_moves()`](../src/negamax.c#L488) | 6.0% |
| [`add_piece_square()`](../src/negamax.c#L53) | 5.2% |
| [`change_eval_piece()`](../src/negamax.c#L897) | 4.1% |
| [`generate_pawn_moves()`](../src/negamax.c#L425) | 2.8% |
| [`unmake_move()`](../src/negamax.c#L728) | 2.8% |
| [`calculate_attacks()`](../src/negamax.c#L228) | 2.1% |

Move-list and board-update bookkeeping (`make_move`, `unmake_move`, piece-list
updates, and incremental evaluation) accounts for roughly 37% of the sampled
self time across these functions.

## Completed: Bitboard King-Safety Attack Checks

Replaced the square-by-square slider scan in `is_square_attacked_direct()` with
precomputed queen-ray masks intersected with combined occupancy. The nearest
blocker is found with a direction-aware bit scan, then checked for the matching
attacking piece. Knight checks now use the generated knight target table; pawn
checks retain direct source-square tests.

The new check matched the reference implementation and the cached attack map
for every square and both sides across six test positions. The existing
negamax/perft and UCI test suites pass.

For a local microbenchmark, five alternating 2-million-call runs measured
median attack-check latency of 14.87 ns for the reference and 9.40 ns for the
bitboard version (about 37% lower). Three alternating depth-7 full-suite pairs
searched the same 191,187,325 nodes and returned identical best moves across
all 32 positions. Median elapsed time decreased from 18,770.8 ms to 17,051.2 ms
(about 9.2%); median throughput increased from roughly 10.19M to 11.21M NPS.

## Follow-up Profile After Bitboard Attack Checks

The replacement [`perf.data`](../perf.data) was captured on the same Ryzen 7
7700X for about 16.9 seconds. It contains approximately 16K
`cpu/cycles/P` samples with no lost samples, and its executable build ID matches
the local benchmark binary.

| Function | Self samples |
| --- | ---: |
| [`order_moves()`](../src/negamax.c#L977) | 13.3% |
| [`is_square_attacked_direct()`](../src/negamax.c#L292) | 12.8% |
| [`make_move()`](../src/negamax.c#L638) | 11.6% |
| [`negamax()`](../src/negamax.c#L1006) | 8.1% |
| [`remove_piece_square()`](../src/negamax.c#L71) | 7.5% |
| [`set_piece()`](../src/negamax.c#L88) | 7.0% |
| [`generate_sliding_ray_moves()`](../src/negamax.c#L488) | 6.1% |
| [`add_piece_square()`](../src/negamax.c#L53) | 5.7% |
| [`change_eval_piece()`](../src/negamax.c#L897) | 4.9% |
| [`unmake_move()`](../src/negamax.c#L728) | 3.9% |
| [`generate_pawn_moves()`](../src/negamax.c#L425) | 3.3% |

The attack-check share is down from 22.9% in the baseline profile to 12.8%
(about 44% lower as a share of samples), consistent with the local benchmark
improvement. `order_moves()` is now the largest individual hotspot. Move
ordering and board-state updates remain the best areas to investigate next;
the profile is still dominated by search work rather than attack-map building
or static evaluation.

## Potential Improvements

1. **Reduce move-ordering work.** `order_moves()` scores and insertion-sorts
   the full move list at each node. Try putting a valid PV move first, then
   ordering captures separately and leaving quiet moves unsorted, or selecting
   the next best move lazily so beta cutoffs avoid sorting moves never searched.
   Track both elapsed time and node count, since ordering changes can affect
   pruning.

2. **Reduce piece-list update costs.** `add_piece_square()` inserts in sorted
   order and `remove_piece_square()` scans and shifts entries. A square-to-list
   index plus swap removal/appending could make updates constant-time; per-type
   bitboards are another option. These approaches change piece iteration order
   (the current tests assert sorted lists), so validate board consistency,
   perft, and search results as well as speed.

3. **Revisit sliding-ray generation after the larger hotspots.** The shared
   bitboard ray walker still accounts for about 6% of self samples. Magic
   attack tables or another occupancy-to-attack lookup could reduce
   per-ray blocker and target-bit processing, but profile-guided benchmarks
   should decide whether the extra tables and complexity are worthwhile.

4. **Defer smaller hotspots.** Pawn generation, attack-map construction, and
   evaluation each account for substantially less time in this profile. They
   are lower priority until the larger costs are addressed.

For each experiment, use the same positions, compiler flags, and search limits;
run alternating benchmark pairs and record both nodes and elapsed time. The
profile identifies where time is spent, but does not guarantee that a local
micro-optimization improves full-search throughput.
