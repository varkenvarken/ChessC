#include "negamax.h"

#include <stdio.h>
#include <string.h>

/* Chessboard representation:
 * - Pieces use signed values: positive is White, negative is Black.
 * - Squares are rank-major: rank * 8 + file.
 */
enum {
    EMPTY = 0,

    WHITE = 1,
    BLACK = -1,

    PAWN = 1,
    KNIGHT = 2,
    BISHOP = 3,
    ROOK = 4,
    QUEEN = 5,
    KING = 6,

    BOARD_WIDTH = 8,
    BOARD_SIZE = BOARD_WIDTH * BOARD_WIDTH,

    WHITE_PAWN_START_RANK = 1,
    BLACK_PAWN_START_RANK = 6,
    LAST_RANK = BOARD_WIDTH - 1,

    PV_MOVE_PRIORITY = 1000000,
    STOP_CHECK_INTERVAL = 2048,
    MAX_PROMOTION_TYPES = 4
};

static int char_to_piece(char character) {
    int side = (character >= 'A' && character <= 'Z') ? WHITE : BLACK;
    char lower_character =
        (character >= 'A' && character <= 'Z')
            ? (char)(character - 'A' + 'a')
            : character;

    switch (lower_character) {
        case 'p': return side * PAWN;
        case 'n': return side * KNIGHT;
        case 'b': return side * BISHOP;
        case 'r': return side * ROOK;
        case 'q': return side * QUEEN;
        case 'k': return side * KING;
        default:  return EMPTY;
    }
}

static void board_from_fen(Board *board, const char *fen) {
    memset(board, 0, sizeof(*board));
    board->side_to_move = WHITE;

    char fen_buffer[256];
    snprintf(fen_buffer, sizeof(fen_buffer), "%s", fen);

    char *save_pointer = NULL;
    char *placement = strtok_r(fen_buffer, " \t", &save_pointer);
    char *side_to_move = strtok_r(NULL, " \t", &save_pointer);

    int rank = LAST_RANK;
    int file = 0;

    for (const char *fen_character = placement;
         fen_character && *fen_character;
         fen_character++) {
        if (*fen_character == '/') {
            rank--;
            file = 0;
        } else if (*fen_character >= '1' && *fen_character <= '8') {
            file += (*fen_character - '0');
        } else {
            int piece = char_to_piece(*fen_character);
            if (piece != EMPTY && rank >= 0 && rank < BOARD_WIDTH &&
                file >= 0 && file < BOARD_WIDTH) {
                board->sq[rank * BOARD_WIDTH + file] = piece;
            }
            file++;
        }
    }

    if (side_to_move && strcmp(side_to_move, "b") == 0) {
        board->side_to_move = BLACK;
    }
}

static int square_from_uci(const char *uci_square) {
    if (!uci_square || uci_square[0] < 'a' || uci_square[0] > 'h' ||
        uci_square[1] < '1' || uci_square[1] > '8') {
        return -1;
    }

    return (uci_square[1] - '1') * BOARD_WIDTH +
           (uci_square[0] - 'a');
}

static void move_to_uci(Move move, char *buffer, size_t buffer_size) {
    int from_file = move.from % BOARD_WIDTH;
    int from_rank = move.from / BOARD_WIDTH;
    int to_file = move.to % BOARD_WIDTH;
    int to_rank = move.to / BOARD_WIDTH;

    if (move.promo) {
        snprintf(buffer, buffer_size, "%c%d%c%d%c",
                 'a' + from_file, from_rank + 1,
                 'a' + to_file, to_rank + 1, move.promo);
    } else {
        snprintf(buffer, buffer_size, "%c%d%c%d",
                 'a' + from_file, from_rank + 1,
                 'a' + to_file, to_rank + 1);
    }
}

static bool moves_equal(Move first, Move second) {
    return first.from == second.from &&
           first.to == second.to &&
           first.promo == second.promo;
}

static int piece_value(int piece) {
    static const int PIECE_VALUES[KING + 1] = {
        0,       /* Empty */
        100,     /* Pawn */
        320,     /* Knight */
        330,     /* Bishop */
        500,     /* Rook */
        900,     /* Queen */
        20000    /* King */
    };

    int absolute_piece = piece < 0 ? -piece : piece;
    return (absolute_piece >= EMPTY && absolute_piece <= KING)
        ? PIECE_VALUES[absolute_piece]
        : EMPTY;
}

/* Returns pseudo-legal moves. Legality is checked after make_move by ensuring
 * that the moving side's king is not attacked. */
static int generate_pseudo_legal_moves(const Board *board, Move *output_moves) {
    int move_count = 0;
    int side_to_move = board->side_to_move;

    for (int square = 0; square < BOARD_SIZE; square++) {
        int piece = board->sq[square];
        if (piece == EMPTY ||
            (piece > EMPTY ? WHITE : BLACK) != side_to_move) {
            continue;
        }

        int piece_type = piece > EMPTY ? piece : -piece;
        int rank = square / BOARD_WIDTH;
        int file = square % BOARD_WIDTH;

        if (piece_type == PAWN) {
            int next_rank = rank + side_to_move;

            if (next_rank >= 0 && next_rank < BOARD_WIDTH) {
                int forward_square = next_rank * BOARD_WIDTH + file;

                if (board->sq[forward_square] == EMPTY) {
                    bool reaches_promotion_rank =
                        (side_to_move == WHITE && next_rank == LAST_RANK) ||
                        (side_to_move == BLACK && next_rank == 0);

                    if (reaches_promotion_rank) {
                        const char promotion_pieces[MAX_PROMOTION_TYPES] =
                            {'q', 'r', 'b', 'n'};

                        for (int promotion_index = 0;
                             promotion_index < MAX_PROMOTION_TYPES &&
                             move_count < MAX_MOVES;
                             promotion_index++) {
                            output_moves[move_count++] =
                                (Move){square, forward_square,
                                       promotion_pieces[promotion_index]};
                        }
                    } else if (move_count < MAX_MOVES) {
                        output_moves[move_count++] =
                            (Move){square, forward_square, 0};

                        int pawn_start_rank =
                            (side_to_move == WHITE)
                                ? WHITE_PAWN_START_RANK
                                : BLACK_PAWN_START_RANK;
                        int double_forward_square =
                            (rank + 2 * side_to_move) * BOARD_WIDTH + file;

                        if (rank == pawn_start_rank &&
                            board->sq[double_forward_square] == EMPTY &&
                            move_count < MAX_MOVES) {
                            output_moves[move_count++] =
                                (Move){square, double_forward_square, 0};
                        }
                    }
                }

                for (int file_offset = -1; file_offset <= 1;
                     file_offset += 2) {
                    int capture_file = file + file_offset;

                    if (capture_file >= 0 && capture_file < BOARD_WIDTH) {
                        int capture_square =
                            next_rank * BOARD_WIDTH + capture_file;
                        int target_piece = board->sq[capture_square];

                        bool is_enemy_capture =
                            target_piece != EMPTY &&
                            (target_piece > EMPTY ? WHITE : BLACK) != side_to_move;

                        if (is_enemy_capture) {
                            bool reaches_promotion_rank =
                                (side_to_move == WHITE && next_rank == LAST_RANK) ||
                                (side_to_move == BLACK && next_rank == 0);

                            if (reaches_promotion_rank) {
                                const char promotion_pieces[MAX_PROMOTION_TYPES] =
                                    {'q', 'r', 'b', 'n'};

                                for (int promotion_index = 0;
                                     promotion_index < MAX_PROMOTION_TYPES &&
                                     move_count < MAX_MOVES;
                                     promotion_index++) {
                                    output_moves[move_count++] =
                                        (Move){square, capture_square,
                                               promotion_pieces[promotion_index]};
                                }
                            } else if (move_count < MAX_MOVES) {
                                output_moves[move_count++] =
                                    (Move){square, capture_square, 0};
                            }
                        }
                    }
                }
            }

        } else if (piece_type == KNIGHT) {
            static const int rank_offsets[8] =
                {-2, -2, -1, -1, 1, 1, 2, 2};
            static const int file_offsets[8] =
                {-1, 1, -2, 2, -2, 2, -1, 1};

            for (int offset_index = 0; offset_index < 8; offset_index++) {
                int destination_rank = rank + rank_offsets[offset_index];
                int destination_file = file + file_offsets[offset_index];

                if (destination_rank >= 0 && destination_rank < BOARD_WIDTH &&
                    destination_file >= 0 && destination_file < BOARD_WIDTH) {
                    int destination_square =
                        destination_rank * BOARD_WIDTH + destination_file;
                    int target_piece = board->sq[destination_square];

                    bool can_move =
                        target_piece == EMPTY ||
                        (target_piece > EMPTY ? WHITE : BLACK) != side_to_move;

                    if (can_move && move_count < MAX_MOVES) {
                        output_moves[move_count++] =
                            (Move){square, destination_square, 0};
                    }
                }
            }

        } else { /* Bishop, rook, queen, or king */
            static const int rank_offsets[8] =
                {-1, -1, -1, 0, 0, 1, 1, 1};
            static const int file_offsets[8] =
                {-1, 0, 1, -1, 1, -1, 0, 1};

            bool is_sliding_piece =
                piece_type == BISHOP ||
                piece_type == ROOK ||
                piece_type == QUEEN;

            for (int direction_index = 0;
                 direction_index < 8;
                 direction_index++) {
                int rank_offset = rank_offsets[direction_index];
                int file_offset = file_offsets[direction_index];

                if (piece_type == BISHOP &&
                    (rank_offset == 0 || file_offset == 0)) {
                    continue;
                }

                if (piece_type == ROOK &&
                    rank_offset != 0 && file_offset != 0) {
                    continue;
                }

                int destination_rank = rank + rank_offset;
                int destination_file = file + file_offset;

                while (destination_rank >= 0 &&
                       destination_rank < BOARD_WIDTH &&
                       destination_file >= 0 &&
                       destination_file < BOARD_WIDTH) {
                    int destination_square =
                        destination_rank * BOARD_WIDTH + destination_file;
                    int target_piece = board->sq[destination_square];

                    if (target_piece == EMPTY) {
                        if (move_count < MAX_MOVES) {
                            output_moves[move_count++] =
                                (Move){square, destination_square, 0};
                        }
                    } else {
                        bool is_enemy_capture =
                            (target_piece > EMPTY ? WHITE : BLACK) != side_to_move;

                        if (is_enemy_capture && move_count < MAX_MOVES) {
                            output_moves[move_count++] =
                                (Move){square, destination_square, 0};
                        }
                        break;
                    }

                    if (!is_sliding_piece) {
                        break;
                    }

                    destination_rank += rank_offset;
                    destination_file += file_offset;
                }
            }
        }
    }

    return move_count;
}

static UndoInfo make_move(Board *board, Move move) {
    UndoInfo undo = {
        .move = move,
        .captured = board->sq[move.to],
        .prev_stm = board->side_to_move,
        .valid = true
    };

    int moving_piece = board->sq[move.from];
    int placed_piece = moving_piece;

    if (move.promo) {
        int promotion_side = moving_piece > EMPTY ? WHITE : BLACK;

        switch (move.promo) {
            case 'q': placed_piece = promotion_side * QUEEN; break;
            case 'r': placed_piece = promotion_side * ROOK; break;
            case 'b': placed_piece = promotion_side * BISHOP; break;
            case 'n': placed_piece = promotion_side * KNIGHT; break;
            default: break;
        }
    }

    board->sq[move.to] = placed_piece;
    board->sq[move.from] = EMPTY;
    board->side_to_move = -board->side_to_move;
    return undo;
}

static void unmake_move(Board *board, UndoInfo undo) {
    if (!undo.valid) {
        return;
    }

    board->side_to_move = undo.prev_stm;

    int restored_piece = board->sq[undo.move.to];
    if (undo.move.promo) {
        restored_piece = (restored_piece > EMPTY ? WHITE : BLACK) * PAWN;
    }

    board->sq[undo.move.from] = restored_piece;
    board->sq[undo.move.to] = undo.captured;
}

static void apply_uci_move_str(Board *board, const char *uci_move) {
    if (!uci_move || strlen(uci_move) < 4) {
        return;
    }

    Move move = {
        .from = square_from_uci(uci_move),
        .to = square_from_uci(uci_move + 2),
        .promo = (strlen(uci_move) >= 5) ? uci_move[4] : 0
    };

    if (move.from >= 0 && move.to >= 0) {
        (void)make_move(board, move);
    }
}

static bool is_king_attacked(const Board *board, int defending_side) {
    int king_piece = defending_side * KING;
    int king_square = -1;

    for (int square = 0; square < BOARD_SIZE; square++) {
        if (board->sq[square] == king_piece) {
            king_square = square;
            break;
        }
    }

    if (king_square < 0) {
        return true;
    }

    Board attack_board = *board;
    attack_board.side_to_move = -defending_side;

    Move opposing_moves[MAX_MOVES];
    int opposing_move_count =
        generate_pseudo_legal_moves(&attack_board, opposing_moves);

    for (int move_index = 0;
         move_index < opposing_move_count;
         move_index++) {
        if (opposing_moves[move_index].to == king_square) {
            return true;
        }
    }

    return false;
}

static int evaluate_stm(const Board *board) {
    int score = 0;

    for (int square = 0; square < BOARD_SIZE; square++) {
        int piece = board->sq[square];
        if (piece == EMPTY) {
            continue;
        }

        int value = piece_value(piece);
        bool belongs_to_side_to_move =
            (piece > EMPTY ? WHITE : BLACK) == board->side_to_move;

        score += belongs_to_side_to_move ? value : -value;
    }

    return score;
}

/* =========================================================================
 * ITERATIVE-DEEPENING NEGAMAX WITH ALPHA-BETA AND STOP FLAG
 * ========================================================================= */

static inline bool should_stop(const atomic_bool *stop_flag) {
    return stop_flag != NULL &&
           atomic_load_explicit(stop_flag, memory_order_acquire);
}

static void order_moves(const Board *board,
                        Move *moves,
                        int move_count,
                        Move principal_variation_move) {
    int move_scores[MAX_MOVES];

    for (int move_index = 0; move_index < move_count; move_index++) {
        if (moves_equal(moves[move_index], principal_variation_move)) {
            move_scores[move_index] = PV_MOVE_PRIORITY;
        } else {
            int victim_piece = board->sq[moves[move_index].to];
            int attacker_piece = board->sq[moves[move_index].from];

            move_scores[move_index] =
                victim_piece != EMPTY
                    ? (10 * piece_value(victim_piece) -
                       piece_value(attacker_piece))
                    : 0;
        }
    }

    /* Stable insertion sort keeps capture and principal-variation ordering
     * deterministic. */
    for (int move_index = 1; move_index < move_count; move_index++) {
        Move move = moves[move_index];
        int move_score = move_scores[move_index];
        int insertion_index = move_index - 1;

        while (insertion_index >= 0 &&
               move_scores[insertion_index] < move_score) {
            moves[insertion_index + 1] = moves[insertion_index];
            move_scores[insertion_index + 1] = move_scores[insertion_index];
            insertion_index--;
        }

        moves[insertion_index + 1] = move;
        move_scores[insertion_index + 1] = move_score;
    }
}

static int negamax(Board *board,
                   int depth,
                   int ply,
                   int alpha,
                   int beta,
                   Move principal_variation_move,
                   const atomic_bool *stop_flag,
                   SearchContext *search_context) {
    if (should_stop(stop_flag)) {
        search_context->aborted = true;
        return 0;
    }

    board->nodes++;

    if ((board->nodes & (STOP_CHECK_INTERVAL - 1)) == 0 &&
        should_stop(stop_flag)) {
        search_context->aborted = true;
        return 0;
    }

    if (depth <= 0) {
        return evaluate_stm(board);
    }

    Move pseudo_legal_moves[MAX_MOVES];
    int pseudo_legal_count =
        generate_pseudo_legal_moves(board, pseudo_legal_moves);

    order_moves(board, pseudo_legal_moves, pseudo_legal_count,
                principal_variation_move);

    int legal_move_count = 0;
    int best_score = -INF_SCORE;

    for (int move_index = 0;
         move_index < pseudo_legal_count;
         move_index++) {
        int moving_side = board->side_to_move;
        UndoInfo undo = make_move(board, pseudo_legal_moves[move_index]);

        if (is_king_attacked(board, moving_side)) {
            unmake_move(board, undo);
            continue;
        }

        legal_move_count++;

        int move_score =
            -negamax(board, depth - 1, ply + 1,
                     -beta, -alpha, (Move){0},
                     stop_flag, search_context);

        unmake_move(board, undo);

        if (search_context->aborted) {
            return 0;
        }

        if (move_score > best_score) {
            best_score = move_score;
        }

        if (move_score > alpha) {
            alpha = move_score;
            if (alpha >= beta) {
                break;
            }
        }
    }

    if (legal_move_count == 0) {
        if (is_king_attacked(board, board->side_to_move)) {
            return -MATE_SCORE + ply;
        }
        return 0;
    }

    return best_score;
}

static void search_root_iteration(Board *board,
                                  int depth,
                                  int *alpha,
                                  int *beta,
                                  Move previous_best_move,
                                  Move *iteration_best_move,
                                  int *iteration_score,
                                  const atomic_bool *stop_flag,
                                  SearchContext *search_context) {
    Move pseudo_legal_moves[MAX_MOVES];
    int pseudo_legal_count =
        generate_pseudo_legal_moves(board, pseudo_legal_moves);

    order_moves(board, pseudo_legal_moves, pseudo_legal_count,
                previous_best_move);

    int best_score = -INF_SCORE;
    Move best_move = previous_best_move;
    bool found_legal_move = false;

    int root_alpha = *alpha;
    int root_beta = *beta;

    for (int move_index = 0;
         move_index < pseudo_legal_count;
         move_index++) {
        if (should_stop(stop_flag)) {
            search_context->aborted = true;
            return;
        }

        int moving_side = board->side_to_move;
        UndoInfo undo = make_move(board, pseudo_legal_moves[move_index]);

        if (is_king_attacked(board, moving_side)) {
            unmake_move(board, undo);
            continue;
        }

        if (!found_legal_move) {
            best_move = pseudo_legal_moves[move_index];
            found_legal_move = true;
        }

        int move_score =
            -negamax(board, depth - 1, 1,
                     -root_beta, -root_alpha, (Move){0},
                     stop_flag, search_context);

        unmake_move(board, undo);

        if (search_context->aborted) {
            return;
        }

        if (move_score > best_score) {
            best_score = move_score;
            best_move = pseudo_legal_moves[move_index];
        }

        if (move_score > root_alpha) {
            root_alpha = move_score;
            if (root_alpha >= root_beta) {
                break;
            }
        }
    }

    if (!found_legal_move) {
        *iteration_score =
            is_king_attacked(board, board->side_to_move)
                ? -MATE_SCORE
                : 0;
        *iteration_best_move = (Move){0};
        return;
    }

    *iteration_best_move = best_move;
    *iteration_score = best_score;
    *alpha = root_alpha;
    *beta = root_beta;
}

void search_best_move(const GameState *game,
                      const SearchLimits *limits,
                      const atomic_bool *stop_flag,
                      char *out_bestmove,
                      size_t out_size) {
    Board board;
    board_from_fen(&board,
                   game->use_startpos ? START_FEN : game->start_fen);

    for (int move_index = 0;
         move_index < game->move_count;
         move_index++) {
        apply_uci_move_str(&board, game->moves[move_index]);
    }

    board.nodes = 0;

    Move fallback_move = {0};
    bool has_fallback_move = false;

    {
        Move pseudo_legal_moves[MAX_MOVES];
        int pseudo_legal_count =
            generate_pseudo_legal_moves(&board, pseudo_legal_moves);

        for (int move_index = 0;
             move_index < pseudo_legal_count;
             move_index++) {
            int moving_side = board.side_to_move;
            UndoInfo undo = make_move(&board,
                                      pseudo_legal_moves[move_index]);

            bool is_illegal =
                is_king_attacked(&board, moving_side);

            unmake_move(&board, undo);

            if (!is_illegal) {
                fallback_move = pseudo_legal_moves[move_index];
                has_fallback_move = true;
                break;
            }
        }
    }

    Move completed_best_move = fallback_move;
    bool has_completed_iteration = has_fallback_move;

    int target_depth = limits->depth > 0 ? limits->depth : 64;

    for (int depth = 1; depth <= target_depth; depth++) {
        if (should_stop(stop_flag)) {
            break;
        }

        SearchContext search_context = {
            .aborted = false,
            .score = 0,
            .best_move = completed_best_move
        };

        int alpha = -INF_SCORE;
        int beta = INF_SCORE;
        Move iteration_best_move = completed_best_move;
        int iteration_score = 0;

        search_root_iteration(&board, depth,
                              &alpha, &beta,
                              completed_best_move,
                              &iteration_best_move,
                              &iteration_score,
                              stop_flag,
                              &search_context);

        if (search_context.aborted || should_stop(stop_flag)) {
            break;
        }

        completed_best_move = iteration_best_move;
        has_completed_iteration = true;

        char move_string[MAX_MOVE_LEN];
        move_to_uci(completed_best_move,
                    move_string,
                    sizeof(move_string));

        printf("info depth %d score cp %d nodes %llu pv %s\n",
               depth,
               iteration_score,
               (unsigned long long)board.nodes,
               move_string);
    }

    if (has_completed_iteration) {
        move_to_uci(completed_best_move,
                    out_bestmove,
                    out_size);
    } else {
        snprintf(out_bestmove, out_size, "0000");
    }
}
