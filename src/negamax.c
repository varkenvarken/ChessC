#include "negamax.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* =========================================================================
 * BOARD / MOVE HELPERS (REPLACE STUB PARTS WITH FULL RULES & TT/EVAL)
 * ========================================================================= */

static int char_to_piece(char c) {
    int sign = (c >= 'A' && c <= 'Z') ? 1 : -1;
    char lc = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    switch (lc) {
        case 'p': return sign * 1;
        case 'n': return sign * 2;
        case 'b': return sign * 3;
        case 'r': return sign * 4;
        case 'q': return sign * 5;
        case 'k': return sign * 6;
        default:  return 0;
    }
}

static void board_from_fen(Board *b, const char *fen) {
    memset(b, 0, sizeof(*b));
    b->side_to_move = 1;

    char buf[256];
    snprintf(buf, sizeof(buf), "%s", fen);

    char *saveptr = NULL;
    char *placement = strtok_r(buf, " \t", &saveptr);
    char *stm = strtok_r(NULL, " \t", &saveptr);

    int rank = 7, file = 0;
    for (const char *p = placement; p && *p; p++) {
        if (*p == '/') {
            rank--;
            file = 0;
        } else if (*p >= '1' && *p <= '8') {
            file += (*p - '0');
        } else {
            int pc = char_to_piece(*p);
            if (pc != 0 && rank >= 0 && rank < 8 && file >= 0 && file < 8) {
                b->sq[rank * 8 + file] = pc;
            }
            file++;
        }
    }

    if (stm && strcmp(stm, "b") == 0) {
        b->side_to_move = -1;
    }
}

static int square_from_uci(const char *s) {
    if (!s || s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8') return -1;
    return (s[1] - '1') * 8 + (s[0] - 'a');
}

static void move_to_uci(Move m, char *buf, size_t n) {
    int f_file = m.from % 8, f_rank = m.from / 8;
    int t_file = m.to % 8, t_rank = m.to / 8;
    if (m.promo) {
        snprintf(buf, n, "%c%d%c%d%c", 'a' + f_file, f_rank + 1, 'a' + t_file, t_rank + 1, m.promo);
    } else {
        snprintf(buf, n, "%c%d%c%d", 'a' + f_file, f_rank + 1, 'a' + t_file, t_rank + 1);
    }
}

static bool moves_equal(Move a, Move b) {
    return a.from == b.from && a.to == b.to && a.promo == b.promo;
}

static int piece_value(int p) {
    static const int val[7] = {0, 100, 320, 330, 500, 900, 20000};
    int a = p < 0 ? -p : p;
    return (a >= 0 && a < 7) ? val[a] : 0;
}

static int generate_pseudo_legal_moves(const Board *b, Move *out) {
    int count = 0;
    int stm = b->side_to_move;

    for (int s = 0; s < 64; s++) {
        int p = b->sq[s];
        if (p == 0 || (p > 0 ? 1 : -1) != stm) continue;

        int pt = p > 0 ? p : -p;
        int r = s / 8, f = s % 8;

        if (pt == 1) { // Pawn (basic push, double push from start rank, diagonal capture)
            int nr = r + stm;
            if (nr >= 0 && nr < 8) {
                int fwd = nr * 8 + f;
                if (b->sq[fwd] == 0) {
                    if ((stm == 1 && nr == 7) || (stm == -1 && nr == 0)) {
                        const char promos[4] = {'q', 'r', 'b', 'n'};
                        for (int k = 0; k < 4 && count < MAX_MOVES; k++) {
                            out[count++] = (Move){s, fwd, promos[k]};
                        }
                    } else if (count < MAX_MOVES) {
                        out[count++] = (Move){s, fwd, 0};
                        int start_rank = (stm == 1) ? 1 : 6;
                        int two_fwd = (r + 2 * stm) * 8 + f;
                        if (r == start_rank && b->sq[two_fwd] == 0 && count < MAX_MOVES) {
                            out[count++] = (Move){s, two_fwd, 0};
                        }
                    }
                }
                for (int df = -1; df <= 1; df += 2) {
                    int nf = f + df;
                    if (nf >= 0 && nf < 8) {
                        int cap = nr * 8 + nf;
                        int target = b->sq[cap];
                        if (target != 0 && (target > 0 ? 1 : -1) != stm) {
                            if ((stm == 1 && nr == 7) || (stm == -1 && nr == 0)) {
                                const char promos[4] = {'q', 'r', 'b', 'n'};
                                for (int k = 0; k < 4 && count < MAX_MOVES; k++) {
                                    out[count++] = (Move){s, cap, promos[k]};
                                }
                            } else if (count < MAX_MOVES) {
                                out[count++] = (Move){s, cap, 0};
                            }
                        }
                    }
                }
            }
        } else if (pt == 2) { // Knight
            static const int dr[8] = {-2, -2, -1, -1, 1, 1, 2, 2};
            static const int df[8] = {-1, 1, -2, 2, -2, 2, -1, 1};
            for (int k = 0; k < 8; k++) {
                int nr = r + dr[k], nf = f + df[k];
                if (nr >= 0 && nr < 8 && nf >= 0 && nf < 8) {
                    int t = nr * 8 + nf;
                    int tp = b->sq[t];
                    if ((tp == 0 || (tp > 0 ? 1 : -1) != stm) && count < MAX_MOVES) {
                        out[count++] = (Move){s, t, 0};
                    }
                }
            }
        } else { // Bishop, Rook, Queen, King
            static const int dr[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
            static const int df[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
            bool slide = (pt == 3 || pt == 4 || pt == 5);
            for (int k = 0; k < 8; k++) {
                if (pt == 3 && (dr[k] == 0 || df[k] == 0)) continue;
                if (pt == 4 && (dr[k] != 0 && df[k] != 0)) continue;
                int nr = r + dr[k], nf = f + df[k];
                while (nr >= 0 && nr < 8 && nf >= 0 && nf < 8) {
                    int t = nr * 8 + nf;
                    int tp = b->sq[t];
                    if (tp == 0) {
                        if (count < MAX_MOVES) out[count++] = (Move){s, t, 0};
                    } else {
                        if ((tp > 0 ? 1 : -1) != stm && count < MAX_MOVES) {
                            out[count++] = (Move){s, t, 0};
                        }
                        break;
                    }
                    if (!slide) break;
                    nr += dr[k];
                    nf += df[k];
                }
            }
        }
    }
    return count;
}

static UndoInfo make_move(Board *b, Move m) {
    UndoInfo u = {
        .move = m,
        .captured = b->sq[m.to],
        .prev_stm = b->side_to_move,
        .valid = true
    };
    int moving = b->sq[m.from];
    int placed = moving;
    if (m.promo) {
        int sign = moving > 0 ? 1 : -1;
        switch (m.promo) {
            case 'q': placed = sign * 5; break;
            case 'r': placed = sign * 4; break;
            case 'b': placed = sign * 3; break;
            case 'n': placed = sign * 2; break;
            default: break;
        }
    }
    b->sq[m.to] = placed;
    b->sq[m.from] = 0;
    b->side_to_move = -b->side_to_move;
    return u;
}

static void unmake_move(Board *b, UndoInfo u) {
    if (!u.valid) return;
    b->side_to_move = u.prev_stm;
    int moving = b->sq[u.move.to];
    if (u.move.promo) {
        moving = (moving > 0 ? 1 : -1) * 1; // Restore pawn before promotion
    }
    b->sq[u.move.from] = moving;
    b->sq[u.move.to] = u.captured;
}

static void apply_uci_move_str(Board *b, const char *uci) {
    if (!uci || strlen(uci) < 4) return;
    Move m = {
        .from = square_from_uci(uci),
        .to = square_from_uci(uci + 2),
        .promo = (strlen(uci) >= 5) ? uci[4] : 0
    };
    if (m.from >= 0 && m.to >= 0) {
        (void)make_move(b, m);
    }
}

static bool is_king_attacked(const Board *b, int side_defending) {
    int king_piece = 6 * side_defending;
    int ksq = -1;
    for (int i = 0; i < 64; i++) {
        if (b->sq[i] == king_piece) {
            ksq = i;
            break;
        }
    }
    if (ksq < 0) return true;

    Board tmp = *b;
    tmp.side_to_move = -side_defending;
    Move opp_moves[MAX_MOVES];
    int n = generate_pseudo_legal_moves(&tmp, opp_moves);
    for (int i = 0; i < n; i++) {
        if (opp_moves[i].to == ksq) return true;
    }
    return false;
}

static int evaluate_stm(const Board *b) {
    int score = 0;
    for (int i = 0; i < 64; i++) {
        int p = b->sq[i];
        if (p == 0) continue;
        int v = piece_value(p);
        score += ((p > 0 ? 1 : -1) == b->side_to_move) ? v : -v;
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
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void order_moves(const Board *b, Move *moves, int count, Move pv_move) {
    int scores[MAX_MOVES];
    for (int i = 0; i < count; i++) {
        if (moves_equal(moves[i], pv_move)) {
            scores[i] = 1000000;
        } else {
            int victim = b->sq[moves[i].to];
            int attacker = b->sq[moves[i].from];
            scores[i] = victim != 0 ? (10 * piece_value(victim) - piece_value(attacker)) : 0;
        }
    }

    for (int i = 1; i < count; i++) {
        Move m = moves[i];
        int s = scores[i];
        int j = i - 1;
        while (j >= 0 && scores[j] < s) {
            moves[j + 1] = moves[j];
            scores[j + 1] = scores[j];
            j--;
        }
        moves[j + 1] = m;
        scores[j + 1] = s;
    }
}

static int negamax(
    Board *b,
    int depth,
    int ply,
    int alpha,
    int beta,
    Move pv_move,
    const atomic_bool *stop_flag,
    SearchContext *ctx
) {
    if (should_stop(stop_flag)) {
        ctx->aborted = true;
        return 0;
    }

    b->nodes++;
    if ((b->nodes & 2047ULL) == 0 && should_stop(stop_flag)) {
        ctx->aborted = true;
        return 0;
    }

    if (depth <= 0) {
        return evaluate_stm(b);
    }

    Move pseudo[MAX_MOVES];
    int n_pseudo = generate_pseudo_legal_moves(b, pseudo);
    order_moves(b, pseudo, n_pseudo, pv_move);

    int legal_count = 0;
    int best_score = -INF_SCORE;

    for (int i = 0; i < n_pseudo; i++) {
        int moving_side = b->side_to_move;
        UndoInfo u = make_move(b, pseudo[i]);
        if (is_king_attacked(b, moving_side)) {
            unmake_move(b, u);
            continue;
        }
        legal_count++;

        int score = -negamax(b, depth - 1, ply + 1, -beta, -alpha, (Move){0}, stop_flag, ctx);
        unmake_move(b, u);

        if (ctx->aborted) {
            return 0;
        }

        if (score > best_score) {
            best_score = score;
        }
        if (score > alpha) {
            alpha = score;
            if (alpha >= beta) {
                break;
            }
        }
    }

    if (legal_count == 0) {
        if (is_king_attacked(b, b->side_to_move)) {
            return -MATE_SCORE + ply;
        }
        return 0;
    }

    return best_score;
}

static void search_root_iteration(
    Board *b,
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
    int n_pseudo = generate_pseudo_legal_moves(b, pseudo);
    order_moves(b, pseudo, n_pseudo, prev_best);

    int best_score = -INF_SCORE;
    Move best_move = prev_best;
    bool have_best = false;
    int a = *alpha;
    int b_val = *beta;

    for (int i = 0; i < n_pseudo; i++) {
        if (should_stop(stop_flag)) {
            ctx->aborted = true;
            return;
        }

        int moving_side = b->side_to_move;
        UndoInfo u = make_move(b, pseudo[i]);
        if (is_king_attacked(b, moving_side)) {
            unmake_move(b, u);
            continue;
        }

        if (!have_best) {
            best_move = pseudo[i];
            have_best = true;
        }

        int score = -negamax(b, depth - 1, 1, -b_val, -a, (Move){0}, stop_flag, ctx);
        unmake_move(b, u);

        if (ctx->aborted) {
            return;
        }

        if (score > best_score) {
            best_score = score;
            best_move = pseudo[i];
        }
        if (score > a) {
            a = score;
            if (a >= b_val) {
                break;
            }
        }
    }

    if (!have_best) {
        *iter_score = is_king_attacked(b, b->side_to_move) ? -MATE_SCORE : 0;
        *iter_best = (Move){0};
        return;
    }

    *iter_best = best_move;
    *iter_score = best_score;
    *alpha = a;
    *beta = b_val;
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
        int n = generate_pseudo_legal_moves(&board, pseudo);
        for (int i = 0; i < n; i++) {
            int stm = board.side_to_move;
            UndoInfo u = make_move(&board, pseudo[i]);
            bool illegal = is_king_attacked(&board, stm);
            unmake_move(&board, u);
            if (!illegal) {
                fallback_move = pseudo[i];
                has_fallback = true;
                break;
            }
        }
    }

    Move completed_best = fallback_move;
    bool has_completed = has_fallback;

    int target_depth = limits->depth > 0 ? limits->depth : 64;

    for (int d = 1; d <= target_depth; d++) {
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
            &board, d, &alpha, &beta, completed_best,
            &iter_best, &iter_score, stop_flag, &ctx
        );

        if (ctx.aborted || should_stop(stop_flag)) {
            break;
        }

        completed_best = iter_best;
        has_completed = true;

        if (report_info) {
            char mv_str[MAX_MOVE_LEN];
            move_to_uci(completed_best, mv_str, sizeof(mv_str));
            uint64_t now_ns = monotonic_time_ns();
            uint64_t elapsed_ns = now_ns >= start_ns ? now_ns - start_ns : 0;
            uint64_t elapsed_ms = elapsed_ns / 1000000ULL;
            uint64_t nps = elapsed_ns == 0 ? 0 :
                (uint64_t)(((long double)board.nodes * 1000000000.0L) / elapsed_ns);
            printf("info depth %d score cp %d nodes %llu time %llu nps %llu pv %s\n",
                   d, iter_score, (unsigned long long)board.nodes,
                   (unsigned long long)elapsed_ms, (unsigned long long)nps, mv_str);
        }
    }

    if (has_completed) {
        move_to_uci(completed_best, out_bestmove, out_size);
    } else {
        snprintf(out_bestmove, out_size, "0000");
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
