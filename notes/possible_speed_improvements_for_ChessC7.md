# ChessC7 Findings and Improvement Options

Last updated: 2026-11-30

## Current Findings

### Opening selection and tournament results

- `OwnBook` defaults to `true` in `src/uci_server.c`.
- `opening_book_find_move` in `src/opening_book.c` returns the move from the first matching line in `src/opening_book.txt`. It does not randomize among compatible lines. From the start position this causes the engine to follow the first Italian Game line, explaining why the earlier head-to-head PGNs repeatedly reached the same Giuoco Piano position.
- The varied-opening matches used 500 completed games each with 250 games per color. C7 scored 51.1% against C3 (136 wins, 239 draws, 125 losses; about +8 score-derived Elo) and 54.4% against C4 (164 wins, 216 draws, 120 losses; about +31 score-derived Elo). These are modest, uncertain results, not proof of a stable rating gap.
- The varied PGNs contain 76 distinct first-20-ply lines against C3 and 88 against C4. C7's color splits were 52.4% White / 49.8% Black against C3, and 58.4% White / 50.4% Black against C4. The earlier Giuoco-only results were therefore a poor estimate of general relative strength.
- For engine-strength tests, disable each engine's `OwnBook` and let cutechess select from a shared PGN opening suite. For testing ChessC's own book, fix selection to choose among compatible next moves rather than taking the first matching line. Prefer a reproducible per-game seed and test that identical positions can select all expected book moves.

### Current search and evaluation

- Search uses iterative-deepening alpha-beta. Recursive calls pass an empty `pv_move`; the previous iteration's move is used only at the root.
- `order_moves` prioritizes the supplied PV move and captures, then uses insertion sort. It has no transposition-table move, killer moves, or history heuristic. Move ordering affects pruning and can affect playing strength under time limits.
- Leaf evaluation is material plus fixed piece-square tables for non-kings and a middlegame/endgame table for kings. The endgame flag is cached and refreshed when captures or promotions can change the material phase. There is no quiescence search, so the fixed-depth horizon can evaluate a position immediately after a capture sequence begins.
- The current `generate_pseudo_legal_moves` is already piece-list based; it does not scan all 64 squares. The older `possible_speed_improvements.md` suggestion to replace a 64-square scan with piece lists is stale for C7.

### Latest profile

The updated `perf.report2` / `perf.callgraph2`, collected after direct king-square attack detection, attributes these approximate child shares under recursive search:

| Area | Approx. share |
| --- | ---: |
| `make_move` | 24.2% |
| `generate_pseudo_legal_moves` | 17.8% |
| `unmake_move` | 13.8% |
| `order_moves` | 11.4% |
| `calculate_attacks` through castling checks | 4.1% |
| `is_square_attacked_direct` | 1.5% |

Call-tree shares overlap and should not be summed as exclusive CPU time. The earlier profile attributed about 28% to full attack-map construction in king-safety checks; the direct query reduced that path substantially. The current profile shifts attention to move state updates, generation, and ordering. The benchmark remains the authority for measured speed, since profile percentages alone do not quantify end-to-end NPS gains.

## Prioritized Options

### 1. Add a transposition table

This is the strongest candidate for improving both search efficiency and move quality. Add a Zobrist position key and a bounded table storing key, depth, score, bound type, and best move. Probe for cutoffs only when depth and alpha-beta bound permit; use the stored move first for ordering even when the score cannot cut off. Normalize mate scores by ply when storing and retrieving. Add tests for key stability through make/unmake, collision handling, bound semantics, and mate scores.

### 2. Add quiescence search

At depth zero, search captures and promotions until a quiet position is reached, instead of evaluating in the middle of a tactical exchange. If the side to move is in check, search all legal evasions and do not use stand-pat. Add tactical regression positions and guard against runaway check/evasion sequences. Compare tactical test outcomes and fixed-depth performance before tuning evaluation complexity.

### 3. Improve evaluation incrementally

Keep material and existing PSTs as the baseline. Add one measurable feature at a time, such as pawn structure (passed, isolated, doubled pawns), bishop pair, mobility, and king safety. Replace the single threshold phase switch with a tapered phase blend so king and other phase-sensitive terms change smoothly. Use paired self-play to tune weights; ensure evaluation symmetry under color/rank reflection and test make/unmake cache consistency.

### 4. Reduce make/unmake and piece-list cost

The profile shows `make_move`, `unmake_move`, and their `set_piece` / list maintenance descendants as significant costs. `add_piece_square` and `remove_piece_square` preserve sorted piece lists, which requires element shifts. An O(1) swap-remove list is a possible experiment, but it changes generated move order; that can alter alpha-beta pruning and playing strength even if legal moves are unchanged. Preserve a deterministic tie-break order or measure strength as well as NPS. Cover captures, en passant, castling, promotion, and full board/evaluation restoration.

### 5. Improve move ordering

After a transposition-table hash move, consider MVV-LVA or SEE for captures, then killer moves and a history heuristic for quiet moves. The current capture score reads the destination square, so en-passant captures are not recognized as captures by that score. Benchmark ordering changes with identical node counts where possible; run strength matches because different ordering changes the search tree.

### 6. Fix own-book selection, separately from engine strength

Keep `OwnBook=false` for controlled search-strength matches. For normal play, select uniformly among unique legal next moves from all lines matching the played prefix, rather than selecting the first matching line. Avoid weighting a move multiple times merely because duplicate book lines share that next move. Consider a reproducible seed option and a clear policy for FEN-started games, which the current book lookup does not cover.

## Validation Workflow

- Make one change per experiment and keep the prior executable/source revision available for paired comparisons.
- Run `make test`, including start-position and Kiwipete perft checks. Add focused tests for any changed search, cache, or move-ordering behavior.
- Run the same fixed-depth benchmark positions and compiler flags before and after. Compare elapsed time/NPS, node counts, scores, and best moves; NPS by itself is not a playing-strength result.
- For strength, use a varied shared PGN opening suite, disable `OwnBook` on both engines, pair colors, retain PGNs, and use enough games for the target Elo difference. Configure SPRT bounds if sequential stopping is intended; the earlier report showed `llr 0` with infinite bounds, so it was not an active SPRT test.
- Keep opening-book testing separate: check its selected moves and repertoire distribution directly rather than allowing deterministic book selection to dominate engine comparisons.
