# Possible Speed Improvements

These ideas are based on the supplied `perf.data` profile and source inspection.
That profile, captured before incremental evaluation, contains about 35K CPU
cycle samples over 36 seconds. It helps identify broad hotspots, but profile
shares are still approximate and may include inlined work.

## Completed: Track the Moving Side's King Square

The search previously scanned the board to locate the king after every
pseudo-legal candidate move. King-square tracking was added to the recursive
search, root iteration, and fallback-move validation. Five alternating depth-6
benchmark runs searched the same 4,016,217 nodes; median elapsed time decreased
from 659.0 ms to 595.7 ms. Keep this as a benchmarked optimization, not as a
guaranteed gain on every machine or position set.

## Completed: Incremental Evaluation

The board now caches its material and non-king piece-square score, king
squares, and piece counts used to select the king's endgame table. FEN loading
initializes the cache; `make_move` updates it for ordinary moves, captures,
promotions, en passant, and castling; `unmake_move` restores the previous cache.
Leaf evaluation now uses this state instead of scanning all 64 board squares.

Five alternating depth-6 benchmark pairs searched the same 4,016,217 nodes and
produced the same best move for every position. Median elapsed time decreased
from 603.8 ms to 359.6 ms (about 40% lower).

## Potential Follow-up Work

1. **Piece-centric move generation.** `generate_pseudo_legal_moves` scans all
   64 squares at every search node, including empty squares. Piece lists or
   bitboards could avoid that work and may also provide a foundation for faster
   attack detection. This is a broader board-representation change.

2. **Transposition table.** Add a Zobrist-keyed table to reuse search results
   for positions reached by different move sequences, and use the stored best
   move for ordering. The current iterative deepening invokes recursive search
   with an empty `pv_move`, so a hash move can also improve ordering. Ensure
   entries account for depth, score bounds, and mate-distance normalization.

3. **Further move-ordering work.** `order_moves` accounts for a smaller part of
   the profile than evaluation and move generation. Consider optimizing it
   after the larger opportunities, ideally using the transposition-table move
   first rather than fully sorting every move list.

## Profile Hotspots

Approximate flat sample shares from the updated `perf.data` (35K CPU-cycle
samples over about 36 seconds):

| Area | Samples |
| --- | ---: |
| `negamax` (including inlined work) | 45.6% |
| `generate_pseudo_legal_moves` | 21.1% |
| `is_square_attacked` | 18.6% |
| `order_moves` | 9.8% |
| `make_move` | 2.9% |
| `unmake_move` | 1.1% |

These categories overlap in call paths and should not be summed as exclusive
time. Evaluation and king-safety work may be attributed to inlined call sites
under `negamax`.
