# Possible Speed Improvements

These ideas are based on the supplied `perf.data` profile and source inspection.
The profile contained 630 CPU-cycle samples over about 644 ms, so it is useful
for identifying large hotspots but not for drawing conclusions from small
percentage differences.

## Completed: Track the Moving Side's King Square

The search previously scanned the board to locate the king after every
pseudo-legal candidate move. King-square tracking was added to the recursive
search, root iteration, and fallback-move validation. Five alternating depth-6
benchmark runs searched the same 4,016,217 nodes; median elapsed time decreased
from 659.0 ms to 595.7 ms. Keep this as a benchmarked optimization, not as a
guaranteed gain on every machine or position set.

## Potential Follow-up Work

1. **Incremental evaluation.** `evaluate_stm` scans all 64 squares at every
   leaf and recomputes material, piece-square values, and the king endgame
   phase. Maintain these values as moves are made and undone so leaf evaluation
   can use cached scores. Handle captures, promotions, castling, king movement,
   and phase changes carefully, and verify make/unmake restores all cached
   state.

2. **Piece-centric move generation.** `generate_pseudo_legal_moves` scans all
   64 squares at every search node, including empty squares. Piece lists or
   bitboards could avoid that work and may also provide a foundation for faster
   attack detection. This is a broader board-representation change.

3. **Transposition table.** Add a Zobrist-keyed table to reuse search results
   for positions reached by different move sequences, and use the stored best
   move for ordering. The current iterative deepening invokes recursive search
   with an empty `pv_move`, so a hash move can also improve ordering. Ensure
   entries account for depth, score bounds, and mate-distance normalization.

4. **Further move-ordering work.** `order_moves` accounts for a smaller part of
   the profile than evaluation and move generation. Consider optimizing it
   after the larger opportunities, ideally using the transposition-table move
   first rather than fully sorting every move list.

## Profile Hotspots

Approximate flat sample shares from `perf.data`:

| Area | Samples |
| --- | ---: |
| `negamax` (including inlined work) | 51.7% |
| `generate_pseudo_legal_moves` | 24.9% |
| `is_square_attacked` | 13.5% |
| `order_moves` | 6.7% |
| `make_move` | 1.9% |

These categories overlap in call paths and should not be summed as exclusive
time. In particular, substantial evaluation and king-safety work is inlined
under `negamax`.
