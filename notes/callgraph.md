# `negamax` Call Graph

The graph follows calls made by `negamax` and its reachable helpers. Recursive
edges show the repeated search path. `search_root_iteration` invokes
`negamax` for each legal root move.

```mermaid
flowchart TD
    negamax --> should_stop
    negamax --> evaluate_stm
    negamax --> generate_pseudo_legal_moves
    negamax --> order_moves
    negamax --> make_move
    negamax --> is_king_attacked
    negamax --> unmake_move
    negamax -->|"recursive search"| negamax

    order_moves --> moves_equal
    order_moves --> piece_value

    generate_pseudo_legal_moves --> add_castling_move
    add_castling_move --> is_square_attacked

    make_move --> clear_rook_castling_right
    make_move --> is_castling_move
    make_move --> move_castling_rook

    is_king_attacked --> is_square_attacked

    unmake_move --> is_castling_move
    unmake_move --> move_castling_rook
```

The `evaluate_stm` edge is used at the depth limit. Move generation,
move-ordering, make/unmake, and king-safety checks are used during the
recursive search.
