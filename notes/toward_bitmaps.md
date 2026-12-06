# Hybrid board representation

The engine now combines a square lookup array, per-side/per-piece square lists,
and 64-bit bitmaps. Squares use the existing rank-major index: `a1` is 0 and
`h8` is 63. `WHITE` and `BLACK` remain `1` and `-1`; side-indexed arrays use
index 0 for white and 1 for black.

## Board data

- `sq[64]` gives the signed piece on a square (or `EMPTY`). It is retained for
  constant-time piece lookup in attack rays, captures, display, and compatibility
  with existing engine helpers.
- `pieces[2][KING + 1]` is an array of sorted square lists, each with a count.
  Move generation iterates only the moving side's lists, rather than scanning
  all 64 squares. A list can hold up to 10 entries, covering the legal maximum
  of 8 pawns, 10 knights/bishops/rooks, and 9 queens after promotion.
- `king_squares[2]` caches each king's current square (or `-1` if absent).
- `occupied[2]` has one bit per square occupied by the indexed side. The
  combined occupancy is used for blockers; the individual maps distinguish
  friendly squares from captures.
- `attacked[2]` caches the squares attacked by each side. Each map is calculated
  lazily and independently, then invalidated whenever a piece changes square;
  king safety and castling checks share the cached maps.
- `moved` marks squares currently occupied by pieces that have moved at least
  once. A move transfers the marker to its destination; captures clear it.
- The existing evaluation cache keeps the material/positional score and piece
  counts used to select the king's middlegame or endgame table.

Piece lists, occupancy maps, king locations, and the square array are updated
together by the board piece-update helpers. Move application also updates the
incremental evaluation cache, castling rights, en-passant square, and moved
bitmap. Undo restores those values, the attack-cache state, and the evaluation
snapshot exactly.

## Move generation

For each piece type, generation visits the current side's square list. Sliding
moves walk rank/file directions until the occupancy bitmap finds a blocker;
the square array identifies whether that blocker is friendly or capturable.
Pawn promotions, double moves, en passant, and castling retain the existing
UCI move format and legality checks.

The attack maps include attacked occupied squares and stop slider rays after
the first occupied square. They are internal cached data: callers should not
modify board fields directly, since doing so would desynchronize the redundant
representations.
