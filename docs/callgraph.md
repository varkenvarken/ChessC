# Search Call Graph

This graph follows the production call path from `search_best_move` through
the root iteration and recursive `negamax` search. Helper edges show the main
move generation, make/unmake, ordering, and king-safety work; they omit
low-level board bookkeeping where it would obscure the search flow.

```mermaid
flowchart TD
    search_best_move --> search_best_move_with_metrics
    search_best_move_with_metrics --> board_from_fen
    search_best_move_with_metrics --> apply_uci_move_str
    search_best_move_with_metrics --> generate_pseudo_legal_moves
    search_best_move_with_metrics --> make_move
    search_best_move_with_metrics --> is_king_attacked_at
    search_best_move_with_metrics --> unmake_move
    search_best_move_with_metrics --> search_root_iteration

    search_root_iteration --> generate_pseudo_legal_moves
    search_root_iteration --> order_moves
    search_root_iteration --> should_stop
    search_root_iteration --> make_move
    search_root_iteration --> is_king_attacked_at
    search_root_iteration --> negamax
    search_root_iteration --> unmake_move
    search_root_iteration --> is_king_attacked

    negamax --> should_stop
    negamax --> evaluate_stm
    negamax --> generate_pseudo_legal_moves
    negamax --> order_moves
    negamax --> make_move
    negamax --> is_king_attacked_at
    negamax --> unmake_move
    negamax -->|"recursive search"| negamax
    negamax --> is_king_attacked

    order_moves --> moves_equal
    order_moves --> piece_value

    generate_pseudo_legal_moves --> generate_pawn_moves
    generate_pseudo_legal_moves --> generate_knight_moves
    generate_pseudo_legal_moves --> generate_bishop_moves
    generate_pseudo_legal_moves --> generate_rook_moves
    generate_pseudo_legal_moves --> generate_queen_moves
    generate_pseudo_legal_moves --> generate_king_moves
    generate_king_moves --> add_castling_move
    add_castling_move --> is_square_attacked

    is_king_attacked_at --> is_square_attacked_direct
    is_king_attacked --> find_king_square
    is_king_attacked --> is_king_attacked_at

    make_move --> clear_rook_castling_right
    make_move --> is_castling_move
    make_move --> move_castling_rook
    make_move --> change_eval_piece
    make_move --> set_piece
    make_move --> move_piece
    unmake_move --> is_castling_move
    unmake_move --> move_castling_rook
    unmake_move --> set_piece
    unmake_move --> move_piece
```

`search_best_move_with_metrics` establishes the board, replays the game
history, and finds a legal fallback before beginning iterative deepening. Each
root iteration explores legal moves and calls `negamax` below the root.
`negamax` evaluates at the depth limit, returns mate/draw scores when there
are no legal moves, and otherwise recursively searches ordered legal moves
until the alpha-beta window closes or a stop/node limit aborts the iteration.
