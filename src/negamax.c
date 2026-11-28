#include "negamax.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define DEFAULT_MAX_DEPTH 64
#define PV_MOVE_PRIORITY 1000000
#define CAPTURE_SCORE_SCALE 10
#define STOP_CHECK_INTERVAL 2048ULL
#define STOP_CHECK_MASK (STOP_CHECK_INTERVAL - 1)
#define NANOSECONDS_PER_SECOND 1000000000ULL
#define NANOSECONDS_PER_MILLISECOND 1000000ULL
#define INVALID_SQUARE -1
#define PROMOTION_MOVE_COUNT 4
#define WHITE_PAWN_START_RANK 1
#define BLACK_PAWN_START_RANK 6
#define WHITE_PROMOTION_RANK 7
#define BLACK_PROMOTION_RANK 0
#define NO_MOVE_UCI "0000"

/* =========================================================================
 * BOARD AND MOVE HELPERS
 * ========================================================================= */

static int char_to_piece(char c) {
    int sign = (c >= 'A' && c <= 'Z') ? WHITE : BLACK;
    char lc = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    switch (lc) {
        case 'p': return sign * PAWN;
        case 'n': return sign * KNIGHT;
        case 'b': return sign * BISHOP;
        case 'r': return sign * ROOK;
        case 'q': return sign * QUEEN;
        case 'k': return sign * KING;
        default:  return EMPTY;
    }
}

static void board_from_fen(Board *board, const char *fen) {
    memset(board, 0, sizeof(*board));
    board->side_to_move = WHITE;

    char fen_buffer[256];
    snprintf(fen_buffer, sizeof(fen_buffer), "%s", fen);

    char *saveptr = NULL;
    char *placement = strtok_r(fen_buffer, " \t", &saveptr);
    char *side_field = strtok_r(NULL, " \t", &saveptr);

    int rank = WHITE_PROMOTION_RANK;
    int file = 0;
    for (const char *fen_cursor = placement; fen_cursor && *fen_cursor; fen_cursor++) {
        if (*fen_cursor == '/') {
            rank--;
            file = 0;
        } else if (*fen_cursor >= '1' && *fen_cursor <= '8') {
            file += (*fen_cursor - '0');
        } else {
            int piece = char_to_piece(*fen_cursor);
            if (piece != EMPTY && rank >= 0 && rank < BOARD_RANKS &&
                file >= 0 && file < BOARD_FILES) {
                board->sq[rank * BOARD_FILES + file] = piece;
            }
            file++;
        }
    }

    if (side_field && strcmp(side_field, "b") == 0) {
        board->side_to_move = BLACK;
    }
}

static int square_from_uci(const char *uci_square) {
    if (!uci_square ||
        uci_square[0] < 'a' || uci_square[0] > 'h' ||
        uci_square[1] < '1' || uci_square[1] > '8') {
        return INVALID_SQUARE;
    }
    return (uci_square[1] - '1') * BOARD_FILES +
           (uci_square[0] - 'a');
}

static void move_to_uci(Move move, char *buffer, size_t buffer_size) {
    if (move.from == move.to) {
        snprintf(buffer, buffer_size, "%s", NO_MOVE_UCI);
        return;
    }
    int from_file = move.from % BOARD_FILES;
    int from_rank = move.from / BOARD_FILES;
    int to_file = move.to % BOARD_FILES;
    int to_rank = move.to / BOARD_FILES;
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
    static const int values[KING + 1] = {0, 100, 320, 330, 500, 900, 20000};
    int piece_type = piece < EMPTY ? -piece : piece;
    return (piece_type >= EMPTY && piece_type <= KING) ? values[piece_type] : EMPTY;
}

static int generate_pseudo_legal_moves(const Board *board, Move *out) {
    int count = 0;
    int side_to_move = board->side_to_move;

    for (int square = 0; square < BOARD_SQUARES; square++) {
        int piece = board->sq[square];
        if (piece == EMPTY ||
            (piece > EMPTY ? WHITE : BLACK) != side_to_move) {
            continue;
        }

        int piece_type = piece > EMPTY ? piece : -piece;
        int rank = square / BOARD_FILES;
        int file = square % BOARD_FILES;

        if (piece_type == PAWN) {
            int next_rank = rank + side_to_move;
            if (next_rank >= 0 && next_rank < BOARD_RANKS) {
                int forward_square = next_rank * BOARD_FILES + file;
                if (board->sq[forward_square] == EMPTY) {
                    if ((side_to_move == WHITE &&
                         next_rank == WHITE_PROMOTION_RANK) ||
                        (side_to_move == BLACK &&
                         next_rank == BLACK_PROMOTION_RANK)) {
                        const char promotions[PROMOTION_MOVE_COUNT] =
                            {'q', 'r', 'b', 'n'};
                        for (int promotion = 0;
                             promotion < PROMOTION_MOVE_COUNT &&
                             count < MAX_MOVES;
                             promotion++) {
                            out[count++] = (Move){
                                square, forward_square,
                                promotions[promotion]
                            };
                        }
                    } else if (count < MAX_MOVES) {
                        out[count++] = (Move){square, forward_square, 0};
                        int start_rank =
                            (side_to_move == WHITE)
                                ? WHITE_PAWN_START_RANK
                                : BLACK_PAWN_START_RANK;
                        int double_forward_square =
                            (rank + 2 * side_to_move) * BOARD_FILES + file;
                        if (rank == start_rank &&
                            board->sq[double_forward_square] == EMPTY &&
                            count < MAX_MOVES) {
                            out[count++] = (Move){square, double_forward_square, 0};
                        }
                    }
                }
                for (int file_offset = -1; file_offset <= 1; file_offset += 2) {
                    int capture_file = file + file_offset;
                    if (capture_file >= 0 && capture_file < BOARD_FILES) {
                        int capture_square =
                            next_rank * BOARD_FILES + capture_file;
                        int target = board->sq[capture_square];
                        if (target != EMPTY &&
                            (target > EMPTY ? WHITE : BLACK) != side_to_move) {
                            if ((side_to_move == WHITE &&
                                 next_rank == WHITE_PROMOTION_RANK) ||
                                (side_to_move == BLACK &&
                                 next_rank == BLACK_PROMOTION_RANK)) {
                                const char promotions[PROMOTION_MOVE_COUNT] =
                                    {'q', 'r', 'b', 'n'};
                                for (int promotion = 0;
                                     promotion < PROMOTION_MOVE_COUNT &&
                                     count < MAX_MOVES;
                                     promotion++) {
                                    out[count++] = (Move){
                                        square, capture_square,
                                        promotions[promotion]
                                    };
                                }
                            } else if (count < MAX_MOVES) {
                                out[count++] = (Move){square, capture_square, 0};
                            }
                        }
                    }
                }
            }
        } else if (piece_type == KNIGHT) {
            static const int rank_offsets[8] = {-2, -2, -1, -1, 1, 1, 2, 2};
            static const int file_offsets[8] = {-1, 1, -2, 2, -2, 2, -1, 1};
            for (int offset = 0; offset < 8; offset++) {
                int next_rank = rank + rank_offsets[offset];
                int next_file = file + file_offsets[offset];
                if (next_rank >= 0 && next_rank < BOARD_RANKS &&
                    next_file >= 0 && next_file < BOARD_FILES) {
                    int target_square = next_rank * BOARD_FILES + next_file;
                    int target_piece = board->sq[target_square];
                    if ((target_piece == EMPTY ||
                         (target_piece > EMPTY ? WHITE : BLACK) != side_to_move) &&
                        count < MAX_MOVES) {
                        out[count++] = (Move){square, target_square, 0};
                    }
                }
            }
        } else { /* Sliding pieces and kings share the eight-direction move loop. */
            static const int rank_offsets[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
            static const int file_offsets[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
            bool is_sliding_piece =
                (piece_type == BISHOP || piece_type == ROOK || piece_type == QUEEN);
            for (int offset = 0; offset < 8; offset++) {
                if (piece_type == BISHOP &&
                    (rank_offsets[offset] == 0 || file_offsets[offset] == 0)) {
                    continue;
                }
                if (piece_type == ROOK &&
                    (rank_offsets[offset] != 0 && file_offsets[offset] != 0)) {
                    continue;
                }
                int next_rank = rank + rank_offsets[offset];
                int next_file = file + file_offsets[offset];
                while (next_rank >= 0 && next_rank < BOARD_RANKS &&
                       next_file >= 0 && next_file < BOARD_FILES) {
                    int target_square = next_rank * BOARD_FILES + next_file;
                    int target_piece = board->sq[target_square];
                    if (target_piece == EMPTY) {
                        if (count < MAX_MOVES) {
                            out[count++] = (Move){square, target_square, 0};
                        }
                    } else {
                        if ((target_piece > EMPTY ? WHITE : BLACK) != side_to_move &&
                            count < MAX_MOVES) {
                            out[count++] = (Move){square, target_square, 0};
                        }
                        break;
                    }
                    if (!is_sliding_piece) break;
                    next_rank += rank_offsets[offset];
                    next_file += file_offsets[offset];
                }
            }
        }
    }
    return count;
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
        int side = moving_piece > EMPTY ? WHITE : BLACK;
        switch (move.promo) {
            case 'q': placed_piece = side * QUEEN; break;
            case 'r': placed_piece = side * ROOK; break;
            case 'b': placed_piece = side * BISHOP; break;
            case 'n': placed_piece = side * KNIGHT; break;
            default: break;
        }
    }
    board->sq[move.to] = placed_piece;
    board->sq[move.from] = EMPTY;
    board->side_to_move = -board->side_to_move;
    return undo;
}

static void unmake_move(Board *board, UndoInfo undo) {
    if (!undo.valid) return;
    board->side_to_move = undo.prev_stm;
    int moving_piece = board->sq[undo.move.to];
    if (undo.move.promo) {
        moving_piece = (moving_piece > EMPTY ? WHITE : BLACK) * PAWN;
    }
    board->sq[undo.move.from] = moving_piece;
    board->sq[undo.move.to] = undo.captured;
}

static void apply_uci_move_str(Board *board, const char *uci) {
    if (!uci || strlen(uci) < 4) return;
    Move move = {
        .from = square_from_uci(uci),
        .to = square_from_uci(uci + 2),
        .promo = (strlen(uci) >= 5) ? uci[4] : 0
    };
    if (move.from >= 0 && move.to >= 0) {
        (void)make_move(board, move);
    }
}

static bool is_king_attacked(const Board *board, int side_defending) {
    int king_piece = KING * side_defending;
    int king_square = -1;
    for (int square = 0; square < BOARD_SQUARES; square++) {
        if (board->sq[square] == king_piece) {
            king_square = square;
            break;
        }
    }
    if (king_square < 0) return true;

    Board opponent_view = *board;
    opponent_view.side_to_move = -side_defending;
    Move opp_moves[MAX_MOVES];
    int opponent_move_count =
        generate_pseudo_legal_moves(&opponent_view, opp_moves);
    for (int i = 0; i < opponent_move_count; i++) {
        if (opp_moves[i].to == king_square) return true;
    }
    return false;
}

static int evaluate_stm(const Board *board) {
    int score = 0;
    for (int square = 0; square < BOARD_SQUARES; square++) {
        int piece = board->sq[square];
        if (piece == EMPTY) continue;
        int value = piece_value(piece);
        int piece_side = piece > EMPTY ? WHITE : BLACK;
        score += piece_side == board->side_to_move ? value : -value;
    }
    return score;
}

/* =========================================================================
 * ITERATIVE-DEEPENING NEGAMAX WITH ALPHA-BETA & STOP FLAG
 * ========================================================================= */

static inline bool should_stop(const atomic_bool *stop_flag) {
    return stop_flag != NULL && atomic_load_explicit(stop_flag, memory_order_acquire);
}

static uint64_t monotonic_time_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * NANOSECONDS_PER_SECOND +
           (uint64_t)ts.tv_nsec;
}

static void order_moves(const Board *board, Move *moves, int count, Move pv_move) {
    int scores[MAX_MOVES];
    for (int i = 0; i < count; i++) {
        if (moves_equal(moves[i], pv_move)) {
            scores[i] = PV_MOVE_PRIORITY;
        } else {
            int victim = board->sq[moves[i].to];
            int attacker = board->sq[moves[i].from];
            scores[i] = victim != EMPTY
                ? (CAPTURE_SCORE_SCALE * piece_value(victim) -
                   piece_value(attacker))
                : 0;
        }
    }

    for (int i = 1; i < count; i++) {
        Move move = moves[i];
        int move_score = scores[i];
        int j = i - 1;
        while (j >= 0 && scores[j] < move_score) {
            moves[j + 1] = moves[j];
            scores[j + 1] = scores[j];
            j--;
        }
        moves[j + 1] = move;
        scores[j + 1] = move_score;
    }
}

static int negamax(
    Board *board,
    int depth,
    int ply,
    int alpha,
    int beta,
    Move pv_move,
    const atomic_bool *stop_flag,
    SearchContext *ctx
) {
    /* Abort promptly when the UCI stop flag is set. */
    if (should_stop(stop_flag)) {
        ctx->aborted = true;
        return 0;
    }

    board->nodes++;
    if ((board->nodes & STOP_CHECK_MASK) == 0 && should_stop(stop_flag)) {
        ctx->aborted = true;
        return 0;
    }

    if (depth <= 0) {
        return evaluate_stm(board);
    }

    Move pseudo[MAX_MOVES];
    int pseudo_move_count = generate_pseudo_legal_moves(board, pseudo);
    order_moves(board, pseudo, pseudo_move_count, pv_move);

    int legal_count = 0;
    int best_score = -INF_SCORE;

    for (int i = 0; i < pseudo_move_count; i++) {
        int moving_side = board->side_to_move;
        UndoInfo undo = make_move(board, pseudo[i]);
        if (is_king_attacked(board, moving_side)) {
            unmake_move(board, undo);
            continue;
        }
        legal_count++;

        int score = -negamax(board, depth - 1, ply + 1,
                             -beta, -alpha, (Move){0},
                             stop_flag, ctx);
        unmake_move(board, undo);

        if (ctx->aborted) {
            return 0;
        }

        if (score > best_score) {
            best_score = score;
        }
        /* Alpha-beta pruning: fail early when the window is cut off. */
        if (score > alpha) {
            alpha = score;
            if (alpha >= beta) {
                break;
            }
        }
    }

    if (legal_count == 0) {
        if (is_king_attacked(board, board->side_to_move)) {
            return -MATE_SCORE + ply;
        }
        return 0;
    }

    return best_score;
}

static void search_root_iteration(
    Board *board,
    int depth,
    int *alpha,
    int *beta,
    Move prev_best,
    Move *iter_best,
    int *iter_score,
    const atomic_bool *stop_flag,
    SearchContext *ctx
) {
    Move pseudo[MAX_MOVES];
    int pseudo_move_count = generate_pseudo_legal_moves(board, pseudo);
    order_moves(board, pseudo, pseudo_move_count, prev_best);

    int best_score = -INF_SCORE;
    Move best_move = prev_best;
    bool have_best = false;
    int current_alpha = *alpha;
    int current_beta = *beta;

    for (int i = 0; i < pseudo_move_count; i++) {
        if (should_stop(stop_flag)) {
            ctx->aborted = true;
            return;
        }

        int moving_side = board->side_to_move;
        UndoInfo undo = make_move(board, pseudo[i]);
        if (is_king_attacked(board, moving_side)) {
            unmake_move(board, undo);
            continue;
        }

        if (!have_best) {
            best_move = pseudo[i];
            have_best = true;
        }

        int score = -negamax(board, depth - 1, 1,
                             -current_beta, -current_alpha,
                             (Move){0}, stop_flag, ctx);
        unmake_move(board, undo);

        if (ctx->aborted) {
            return;
        }

        if (score > best_score) {
            best_score = score;
            best_move = pseudo[i];
        }
        if (score > current_alpha) {
            current_alpha = score;
            if (current_alpha >= current_beta) {
                break;
            }
        }
    }

    if (!have_best) {
        *iter_score = is_king_attacked(board, board->side_to_move)
            ? -MATE_SCORE
            : 0;
        *iter_best = (Move){0};
        return;
    }

    *iter_best = best_move;
    *iter_score = best_score;
    *alpha = current_alpha;
    *beta = current_beta;
}

void search_best_move_with_metrics(
    const GameState *game,
    const SearchLimits *limits,
    const atomic_bool *stop_flag,
    char *out_bestmove,
    size_t out_size,
    uint64_t *out_nodes,
    uint64_t *out_elapsed_ns,
    bool report_info
) {
    uint64_t start_ns = monotonic_time_ns();
    Board board;
    board_from_fen(&board, game->use_startpos ? START_FEN : game->start_fen);
    for (int i = 0; i < game->move_count; i++) {
        apply_uci_move_str(&board, game->moves[i]);
    }
    board.nodes = 0;

    Move fallback_move = {0};
    bool has_fallback = false;
    {
        Move pseudo[MAX_MOVES];
        int pseudo_move_count = generate_pseudo_legal_moves(&board, pseudo);
        for (int i = 0; i < pseudo_move_count; i++) {
            int moving_side = board.side_to_move;
            UndoInfo undo = make_move(&board, pseudo[i]);
            bool illegal = is_king_attacked(&board, moving_side);
            unmake_move(&board, undo);
            if (!illegal) {
                fallback_move = pseudo[i];
                has_fallback = true;
                break;
            }
        }
    }

    Move completed_best = fallback_move;
    bool has_completed = has_fallback;

    int target_depth =
        limits->depth > 0 ? limits->depth : DEFAULT_MAX_DEPTH;

    for (int depth = 1; depth <= target_depth; depth++) {
        if (should_stop(stop_flag)) {
            break;
        }

        SearchContext ctx = {
            .aborted = false,
            .score = 0,
            .best_move = completed_best
        };

        int alpha = -INF_SCORE;
        int beta = INF_SCORE;
        Move iter_best = completed_best;
        int iter_score = 0;

        search_root_iteration(
            &board, depth, &alpha, &beta, completed_best,
            &iter_best, &iter_score, stop_flag, &ctx
        );

        if (ctx.aborted || should_stop(stop_flag)) {
            break;
        }

        completed_best = iter_best;
        has_completed = true;

        if (report_info) {
            char move_text[MAX_MOVE_LEN];
            move_to_uci(completed_best, move_text, sizeof(move_text));
            uint64_t now_ns = monotonic_time_ns();
            uint64_t elapsed_ns = now_ns >= start_ns ? now_ns - start_ns : 0;
            uint64_t elapsed_ms =
                elapsed_ns / NANOSECONDS_PER_MILLISECOND;
            uint64_t nps = elapsed_ns == 0 ? 0 :
                (uint64_t)(((long double)board.nodes *
                            (long double)NANOSECONDS_PER_SECOND) / elapsed_ns);
            printf("info depth %d score cp %d nodes %llu time %llu nps %llu pv %s\n",
                   depth, iter_score, (unsigned long long)board.nodes,
                   (unsigned long long)elapsed_ms,
                   (unsigned long long)nps, move_text);
        }
    }

    if (has_completed) {
        move_to_uci(completed_best, out_bestmove, out_size);
    } else {
        snprintf(out_bestmove, out_size, "%s", NO_MOVE_UCI);
    }

    uint64_t end_ns = monotonic_time_ns();
    if (out_nodes) *out_nodes = board.nodes;
    if (out_elapsed_ns) *out_elapsed_ns = end_ns >= start_ns ? end_ns - start_ns : 0;
}

void search_best_move(
    const GameState *game,
    const SearchLimits *limits,
    const atomic_bool *stop_flag,
    char *out_bestmove,
    size_t out_size
) {
    search_best_move_with_metrics(game, limits, stop_flag, out_bestmove, out_size,
                                  NULL, NULL, true);
}
