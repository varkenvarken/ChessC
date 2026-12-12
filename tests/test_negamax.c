#include "../src/negamax.c"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int contains_move(const Move *moves, int count, int from, int to, char promo) {
    for (int i = 0; i < count; ++i) {
        if (moves[i].from == from && moves[i].to == to && moves[i].promo == promo) return 1;
    }
    return 0;
}

static void assert_board_representation_consistent(const Board *board) {
    uint64_t occupied[2] = {0, 0};
    uint64_t listed_squares[2] = {0, 0};
    int counts[2][KING + 1] = {{0}};
    int kings[2] = {INVALID_SQUARE, INVALID_SQUARE};

    for (int square = 0; square < BOARD_SQUARES; square++) {
        int piece = board->sq[square];
        if (piece == EMPTY) continue;
        int side = side_index(piece_side(piece));
        int type = piece_type(piece);
        const PieceList *list = &board->pieces[side][type];
        occupied[side] |= UINT64_C(1) << square;
        counts[side][type]++;
        assert(board->piece_list_index[square] < list->count);
        assert(list->squares[board->piece_list_index[square]] == square);
        if (type == KING) kings[side] = square;
    }

    assert(board->occupied[0] == occupied[0]);
    assert(board->occupied[1] == occupied[1]);
    for (int side = 0; side < 2; side++) {
        assert(board->king_squares[side] == kings[side]);
        for (int type = PAWN; type <= KING; type++) {
            const PieceList *list = &board->pieces[side][type];
            assert(list->count == counts[side][type]);
            for (int i = 0; i < list->count; i++) {
                int square = list->squares[i];
                int piece = board->sq[square];
                uint64_t square_bit = UINT64_C(1) << square;
                assert(piece_type(piece) == type);
                assert(side_index(piece_side(piece)) == side);
                assert((listed_squares[side] & square_bit) == 0);
                listed_squares[side] |= square_bit;
                assert(board->piece_list_index[square] == i);
            }
        }
        assert(listed_squares[side] == occupied[side]);
    }

    for (int side = 0; side < 2; side++) {
        Board rebuilt = *board;
        calculate_attacks(&rebuilt, side);
        if (board->attacked_valid[side]) {
            assert(board->attacked[side] == rebuilt.attacked[side]);
        }
        int attacking_side = side == 0 ? WHITE : BLACK;
        for (int square = 0; square < BOARD_SQUARES; square++) {
            bool expected = (rebuilt.attacked[side] &
                             (UINT64_C(1) << square)) != 0;
            assert(is_square_attacked_direct(
                board, square, attacking_side) == expected);
        }
    }
}

static void assert_boards_equivalent(
    const Board *actual,
    const Board *expected
) {
    assert_board_representation_consistent(actual);
    assert_board_representation_consistent(expected);
    assert(memcmp(actual->sq, expected->sq, sizeof(actual->sq)) == 0);
    assert(memcmp(actual->occupied, expected->occupied,
                  sizeof(actual->occupied)) == 0);
    assert(memcmp(actual->king_squares, expected->king_squares,
                  sizeof(actual->king_squares)) == 0);
    assert(memcmp(actual->attacked, expected->attacked,
                  sizeof(actual->attacked)) == 0);
    assert(memcmp(actual->attacked_valid, expected->attacked_valid,
                  sizeof(actual->attacked_valid)) == 0);
    assert(actual->moved == expected->moved);
    assert(actual->side_to_move == expected->side_to_move);
    assert(actual->castling_rights == expected->castling_rights);
    assert(actual->en_passant_square == expected->en_passant_square);
    assert(actual->nodes == expected->nodes);
    assert(memcmp(&actual->eval, &expected->eval, sizeof(actual->eval)) == 0);
    for (int side = 0; side < 2; side++) {
        for (int type = PAWN; type <= KING; type++) {
            assert(actual->pieces[side][type].count ==
                   expected->pieces[side][type].count);
        }
    }
}

static uint64_t legal_perft(Board *board, int depth) {
    if (depth == 0) return 1;
    Move moves[MAX_MOVES];
    int count = generate_pseudo_legal_moves(board, moves);
    int moving_side = board->side_to_move;
    int king_square = find_king_square(board, moving_side);
    uint64_t nodes = 0;
    for (int i = 0; i < count; i++) {
        int moving_piece = board->sq[moves[i].from];
        int next_king_square = king_square_after_move(
            king_square, moving_side, moving_piece, moves[i]
        );
        UndoInfo undo = make_move(board, moves[i]);
        if (!is_king_attacked_at(board, moving_side, next_king_square)) {
            nodes += legal_perft(board, depth - 1);
        }
        unmake_move(board, undo);
    }
    return nodes;
}

static void test_fen_and_piece_conversion(void) {
    Board board;
    board_from_fen(&board, "4k3/8/8/8/8/8/4P3/4K3 b Kq e3 0 1");
    assert(board.side_to_move == BLACK);
    assert(board.sq[4] == 6);
    assert(board.sq[12] == 1);
    assert(board.sq[60] == -6);
    assert(board.castling_rights ==
           (WHITE_KINGSIDE_CASTLE | BLACK_QUEENSIDE_CASTLE));
    assert(board.en_passant_square == 20);
    assert_board_representation_consistent(&board);
    assert(char_to_piece('Q') == 5);
    assert(char_to_piece('n') == -2);
    assert(char_to_piece('?') == 0);
}

static void test_perft(void) {
    Board board;
    board_from_fen(&board, START_FEN);
    assert(legal_perft(&board, 3) == 8902);

    board_from_fen(
        &board,
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -"
    );
    assert(legal_perft(&board, 1) == 48);
    assert(legal_perft(&board, 2) == 2039);
    assert(legal_perft(&board, 3) == 97862);
}

static void test_move_generation(void) {
    Board board;
    Move moves[MAX_MOVES];
    board_from_fen(&board, "4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
    int count = generate_pseudo_legal_moves(&board, moves);
    assert(contains_move(moves, count, 12, 20, 0));
    assert(contains_move(moves, count, 12, 28, 0));
    assert(contains_move(moves, count, 4, 3, 0));

    board_from_fen(&board, "4k3/P7/8/8/8/8/8/4K3 w - - 0 1");
    count = generate_pseudo_legal_moves(&board, moves);
    assert(contains_move(moves, count, 48, 56, 'q'));
    assert(contains_move(moves, count, 48, 56, 'n'));
}

static void test_en_passant_generation_and_undo(void) {
    Board board;
    Move moves[MAX_MOVES];
    board_from_fen(&board, "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    int count = generate_pseudo_legal_moves(&board, moves);
    assert(contains_move(moves, count, 36, 43, 0));

    Board original = board;
    UndoInfo undo = make_move(&board, (Move){36, 43, 0});
    assert(board.sq[43] == WHITE * PAWN);
    assert(board.sq[35] == EMPTY);
    assert(board.en_passant_square == INVALID_SQUARE);
    unmake_move(&board, undo);
    assert_boards_equivalent(&board, &original);

    board_from_fen(&board, "4k3/8/8/3pP3/8/8/8/4K3 w - - 0 1");
    count = generate_pseudo_legal_moves(&board, moves);
    assert(!contains_move(moves, count, 36, 43, 0));

    board_from_fen(&board, "k7/8/8/K4pPr/8/8/8/8 w - f6 0 1");
    count = generate_pseudo_legal_moves(&board, moves);
    assert(contains_move(moves, count, 38, 45, 0));
    UndoInfo pinned_capture_undo = make_move(&board, (Move){38, 45, 0});
    assert(is_king_attacked(&board, WHITE));
    unmake_move(&board, pinned_capture_undo);

    board_from_fen(&board, "4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
    apply_uci_move_str(&board, "e2e4");
    assert(board.en_passant_square == 20);
}

static void test_castling_generation_and_undo(void) {
    Board board;
    Move moves[MAX_MOVES];
    board_from_fen(&board, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    int count = generate_pseudo_legal_moves(&board, moves);
    assert(contains_move(moves, count, 4, 6, 0));
    assert(contains_move(moves, count, 4, 2, 0));

    Board original = board;
    UndoInfo undo = make_move(&board, (Move){4, 6, 0});
    assert(board.sq[6] == WHITE * KING);
    assert(board.sq[5] == WHITE * ROOK);
    assert(board.sq[7] == EMPTY);
    assert(board.castling_rights ==
           (BLACK_KINGSIDE_CASTLE | BLACK_QUEENSIDE_CASTLE));
    unmake_move(&board, undo);
    assert_boards_equivalent(&board, &original);

    board.side_to_move = BLACK;
    count = generate_pseudo_legal_moves(&board, moves);
    assert(contains_move(moves, count, 60, 62, 0));
    assert(contains_move(moves, count, 60, 58, 0));
    original = board;
    undo = make_move(&board, (Move){60, 58, 0});
    assert(board.sq[58] == BLACK * KING);
    assert(board.sq[59] == BLACK * ROOK);
    assert(board.sq[56] == EMPTY);
    unmake_move(&board, undo);
    assert_boards_equivalent(&board, &original);

    board_from_fen(&board, "k4r2/8/8/8/8/8/8/R3K2R w KQ - 0 1");
    count = generate_pseudo_legal_moves(&board, moves);
    assert(!contains_move(moves, count, 4, 6, 0));
    assert(contains_move(moves, count, 4, 2, 0));

    board_from_fen(&board, "k3r3/8/8/8/8/8/8/R3K2R w KQ - 0 1");
    count = generate_pseudo_legal_moves(&board, moves);
    assert(!contains_move(moves, count, 4, 6, 0));
    assert(!contains_move(moves, count, 4, 2, 0));

    board_from_fen(&board, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    apply_uci_move_str(&board, "a1a8");
    assert((board.castling_rights & WHITE_QUEENSIDE_CASTLE) == 0);
    assert((board.castling_rights & BLACK_QUEENSIDE_CASTLE) == 0);

    board_from_fen(&board, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    apply_uci_move_str(&board, "e1e2");
    assert((board.castling_rights &
            (WHITE_KINGSIDE_CASTLE | WHITE_QUEENSIDE_CASTLE)) == 0);
}

static void test_make_unmake_and_uci_moves(void) {
    Board board;
    board_from_fen(&board, "4k3/P7/8/8/8/8/4P3/4K3 w - - 0 1");
    UndoInfo undo = make_move(&board, (Move){48, 56, 'q'});
    assert(board.sq[56] == 5 && board.sq[48] == 0 && board.side_to_move == -1);
    unmake_move(&board, undo);
    assert(board.sq[48] == 1 && board.sq[56] == 0 && board.side_to_move == 1);

    apply_uci_move_str(&board, "e2e4");
    assert(board.sq[28] == 1 && board.sq[12] == 0 && board.side_to_move == -1);
    apply_uci_move_str(&board, "bad");
    assert(board.side_to_move == -1);
}

static void test_evaluation_and_attacks(void) {
    Board board;
    board_from_fen(&board, "4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
    int e2_pawn_score = evaluate_stm(&board);
    assert(board.eval.score == 100);
    assert(e2_pawn_score == 105);
    board.side_to_move = -1;
    assert(evaluate_stm(&board) == -e2_pawn_score);
    assert(!is_king_attacked(&board, -1));

    board_from_fen(&board, "4k3/8/8/8/4P3/8/8/4K3 w - - 0 1");
    assert(evaluate_stm(&board) == e2_pawn_score + 10);

    board_from_fen(&board, "4k3/4p3/8/8/8/8/8/4K3 b - - 0 1");
    assert(evaluate_stm(&board) == e2_pawn_score);

    board_from_fen(&board, "4k3/8/8/8/4N3/8/8/4K3 w - - 0 1");
    int central_knight_score = evaluate_stm(&board);
    board_from_fen(&board, "4k3/8/8/8/N7/8/8/4K3 w - - 0 1");
    assert(central_knight_score == evaluate_stm(&board) + 50);

    board_from_fen(&board, "4k3/8/8/8/8/8/8/K7 w - - 0 1");
    assert(evaluate_stm(&board) == -20);
    board_from_fen(&board, "4k2r/q7/8/8/8/8/Q7/K6R w - - 0 1");
    assert(evaluate_stm(&board) == 20);

    board_from_fen(&board, "4k3/8/8/8/8/8/4r3/4K3 w - - 0 1");
    assert(is_king_attacked(&board, 1));
}

static void assert_eval_cache_consistent(const Board *board);

static void test_pawn_structure_evaluation(void) {
    Board board;

    const int8_t (*pawn_table)[BOARD_SQUARES] = piece_square_tables();
    for (int file = 0; file < BOARD_FILES; file++) {
        int file_score = pawn_table[PAWN][file];
        for (int rank = 1; rank < BOARD_RANKS; rank++) {
            assert(pawn_table[PAWN][rank * BOARD_FILES + file] == file_score);
        }
    }

    board_from_fen(&board, "4k3/8/8/8/8/1P6/1P6/4K3 w - - 0 1");
    assert(pawn_structure_score(&board, WHITE) == -27);

    board_from_fen(&board, "4k3/8/8/8/8/8/1P6/4K3 w - - 0 1");
    assert(pawn_structure_score(&board, WHITE) == -10);

    board_from_fen(&board, "4k3/8/1P6/8/8/8/8/4K3 w - - 0 1");
    int blocked_score = pawn_structure_score(&board, WHITE);
    board_from_fen(&board, "4k3/2p5/1P6/8/8/8/8/4K3 w - - 0 1");
    assert(pawn_structure_score(&board, WHITE) == blocked_score - 35);

    board_from_fen(&board, "4k3/8/8/8/8/1p6/8/4K3 b - - 0 1");
    int black_blocked_score = pawn_structure_score(&board, BLACK);
    board_from_fen(&board, "4k3/8/8/8/8/1p6/2P5/4K3 b - - 0 1");
    assert(pawn_structure_score(&board, BLACK) == black_blocked_score - 35);

    board_from_fen(&board, "4k3/8/8/8/8/1P6/1P6/4K3 w - - 0 1");
    assert_eval_cache_consistent(&board);
    int original_score = evaluate_stm(&board);
    UndoInfo move = make_move(&board, (Move){17, 25, 0});
    assert_eval_cache_consistent(&board);
    unmake_move(&board, move);
    assert(evaluate_stm(&board) == original_score);
    assert_eval_cache_consistent(&board);
}

static void assert_eval_cache_consistent(const Board *board) {
    assert_board_representation_consistent(board);
    Board rebuilt = *board;
    initialize_eval_state(&rebuilt);
    assert(memcmp(&board->eval, &rebuilt.eval, sizeof(board->eval)) == 0);
    assert(evaluate_stm(board) == evaluate_stm(&rebuilt));
}

static void test_endgame_phase_cache(void) {
    Board board;
    board_from_fen(&board, START_FEN);
    assert(!board.eval.endgame);
    UndoInfo quiet_move = make_move(&board, (Move){12, 28, 0});
    assert(!board.eval.endgame);
    unmake_move(&board, quiet_move);
    assert(!board.eval.endgame);

    board_from_fen(&board, "4k3/P7/8/8/8/8/8/KN2Q3 w - - 0 1");
    assert(board.eval.endgame);
    UndoInfo promotion = make_move(&board, (Move){48, 56, 'n'});
    assert(!board.eval.endgame);
    assert_eval_cache_consistent(&board);
    unmake_move(&board, promotion);
    assert(board.eval.endgame);
    assert_eval_cache_consistent(&board);
}

static void test_incremental_evaluation_updates(void) {
    static const char *positions[] = {
        "r3k2r/ppp2ppp/8/3pP3/8/8/PPP2PPP/R3K2R w KQkq d6 0 1",
        "4k3/P6p/8/8/8/8/p6P/4K3 w - - 0 1",
        "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 1"
    };

    for (size_t position = 0;
         position < sizeof(positions) / sizeof(positions[0]);
         position++) {
        Board board;
        Move moves[MAX_MOVES];
        board_from_fen(&board, positions[position]);
        assert_eval_cache_consistent(&board);

        int move_count = generate_pseudo_legal_moves(&board, moves);
        for (int i = 0; i < move_count; i++) {
            UndoInfo undo = make_move(&board, moves[i]);
            assert_eval_cache_consistent(&board);
            unmake_move(&board, undo);
            assert_eval_cache_consistent(&board);
        }
    }
}

static void test_king_square_tracking(void) {
    Board board;
    board_from_fen(&board, "k2r4/8/8/8/8/8/8/R3K3 w - - 0 1");
    int king_square = find_king_square(&board, WHITE);
    assert(king_square == 4);

    Move rook_move = {0, 8, 0};
    int moving_piece = board.sq[rook_move.from];
    int next_king_square = king_square_after_move(
        king_square, WHITE, moving_piece, rook_move
    );
    UndoInfo undo = make_move(&board, rook_move);
    assert(!is_king_attacked_at(&board, WHITE, next_king_square));
    assert(is_king_attacked_at(&board, WHITE, next_king_square) ==
           is_king_attacked(&board, WHITE));
    unmake_move(&board, undo);

    Move king_move = {4, 3, 0};
    moving_piece = board.sq[king_move.from];
    next_king_square = king_square_after_move(
        king_square, WHITE, moving_piece, king_move
    );
    undo = make_move(&board, king_move);
    assert(is_king_attacked_at(&board, WHITE, next_king_square));
    assert(is_king_attacked_at(&board, WHITE, next_king_square) ==
           is_king_attacked(&board, WHITE));
    unmake_move(&board, undo);

    assert(is_king_attacked_at(&board, WHITE, INVALID_SQUARE));
}

static void test_move_order_and_search_terminals(void) {
    Board board;
    board_from_fen(&board, "4k3/8/8/8/8/8/4p3/3RK3 w - - 0 1");
    Move moves[2] = {{3, 11, 0}, {3, 59, 0}};
    order_moves(&board, moves, 2, (Move){3, 59, 0});
    assert(moves[0].from == 3 && moves[0].to == 59);

    board_from_fen(&board, "4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1");
    Move capture_moves[3] = {{3, 11, 0}, {3, 19, 0}, {3, 35, 0}};
    order_moves(&board, capture_moves, 3, (Move){0});
    assert(capture_moves[0].from == 3 && capture_moves[0].to == 35);
    assert(capture_moves[1].from == 3 && capture_moves[1].to == 11);
    assert(capture_moves[2].from == 3 && capture_moves[2].to == 19);

    SearchContext ctx = {0};
    board_from_fen(&board, "7k/6Q1/5K2/8/8/8/8/8 b - - 0 1");
    assert(negamax(&board, 1, 0, -INF_SCORE, INF_SCORE, (Move){0}, NULL, &ctx) == -MATE_SCORE);
    board_from_fen(&board, "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
    ctx = (SearchContext){0};
    assert(negamax(&board, 1, 0, -INF_SCORE, INF_SCORE, (Move){0}, NULL, &ctx) == 0);

    atomic_bool stop;
    atomic_init(&stop, true);
    ctx = (SearchContext){0};
    assert(negamax(&board, 1, 0, -INF_SCORE, INF_SCORE, (Move){0}, &stop, &ctx) == 0);
    assert(ctx.aborted);
}

static void test_public_search(void) {
    GameState game = {0};
    game.use_startpos = true;
    SearchLimits limits = {.depth = 1};
    char bestmove[MAX_MOVE_LEN];
    search_best_move(&game, &limits, NULL, bestmove, sizeof(bestmove));
    assert(strlen(bestmove) >= 4 && strlen(bestmove) <= 5);

    board_from_fen(&(Board){0}, "7k/6Q1/5K2/8/8/8/8/8 b - - 0 1");
    game.use_startpos = false;
    snprintf(game.start_fen, sizeof(game.start_fen), "%s", "7k/6Q1/5K2/8/8/8/8/8 b - - 0 1");
    search_best_move(&game, &limits, NULL, bestmove, sizeof(bestmove));
    assert(strcmp(bestmove, "0000") == 0);
}

static void test_node_limited_search(void) {
    GameState game = {0};
    game.use_startpos = true;
    SearchLimits limits = {
        .depth = 8,
        .nodes = 100,
        .has_node_limit = true
    };
    char bestmove[MAX_MOVE_LEN];
    uint64_t nodes = 0;
    search_best_move_with_metrics(&game, &limits, NULL, bestmove,
                                  sizeof(bestmove), &nodes, NULL, false);
    assert(nodes == 100);
    assert(strlen(bestmove) >= 4 && strlen(bestmove) <= 5);

    limits.nodes = 0;
    search_best_move_with_metrics(&game, &limits, NULL, bestmove,
                                  sizeof(bestmove), &nodes, NULL, false);
    assert(nodes == 0);
    assert(strlen(bestmove) >= 4 && strlen(bestmove) <= 5);
}

int main(void) {
    test_fen_and_piece_conversion();
    test_perft();
    test_move_generation();
    test_en_passant_generation_and_undo();
    test_castling_generation_and_undo();
    test_make_unmake_and_uci_moves();
    test_evaluation_and_attacks();
    test_pawn_structure_evaluation();
    test_endgame_phase_cache();
    test_incremental_evaluation_updates();
    test_king_square_tracking();
    test_move_order_and_search_terminals();
    test_public_search();
    test_node_limited_search();
    puts("negamax tests: ok");
    return 0;
}
