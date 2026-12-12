#include "negamax.h"
#include "moves.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define DEFAULT_MAX_DEPTH 64
#define PV_MOVE_PRIORITY 1000000
#define CAPTURE_SCORE_SCALE 10
#define DOUBLED_PAWN_PENALTY 12
#define ISOLATED_PAWN_PENALTY 10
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
#define WHITE_QUEENSIDE_ROOK_SQUARE 0
#define WHITE_KINGSIDE_ROOK_SQUARE 7
#define BLACK_QUEENSIDE_ROOK_SQUARE 56
#define BLACK_KINGSIDE_ROOK_SQUARE 63
#define CASTLING_KING_FILE 4
#define CASTLING_QUEENSIDE_DESTINATION_FILE 2
#define CASTLING_QUEENSIDE_ROOK_DESTINATION_FILE 3
#define CASTLING_KINGSIDE_ROOK_DESTINATION_FILE 5
#define CASTLING_KINGSIDE_DESTINATION_FILE 6

/* =========================================================================
 * BOARD AND MOVE HELPERS
 * ========================================================================= */

static int square_from_uci(const char *uci_square);
static void initialize_eval_state(Board *board);
static void change_eval_piece(Board *board, int piece, int delta);
static bool eval_is_endgame(const EvalState *eval);

static int side_index(int side) {
    return side == WHITE ? 0 : 1;
}

static int piece_side(int piece) {
    return piece > EMPTY ? WHITE : BLACK;
}

static int piece_type(int piece) {
    return piece > EMPTY ? piece : -piece;
}

static void add_piece_square(Board *board, int piece, int square) {
    int side = side_index(piece_side(piece));
    PieceList *list = &board->pieces[side][piece_type(piece)];
    if (list->count >= PIECE_LIST_CAPACITY) return;

    int insert = list->count;
    list->squares[insert] = (uint8_t)square;
    board->piece_list_index[square] = (uint8_t)insert;
    list->count++;
    board->occupied[side] |= UINT64_C(1) << square;
    if (piece_type(piece) == KING) {
        board->king_squares[side] = square;
    }
}

static void remove_piece_square(Board *board, int piece, int square) {
    int side = side_index(piece_side(piece));
    PieceList *list = &board->pieces[side][piece_type(piece)];
    int remove_index = board->piece_list_index[square];
    int last_index = --list->count;
    if (remove_index != last_index) {
        int moved_square = list->squares[last_index];
        list->squares[remove_index] = (uint8_t)moved_square;
        board->piece_list_index[moved_square] = (uint8_t)remove_index;
    }
    board->occupied[side] &= ~(UINT64_C(1) << square);
    if (piece_type(piece) == KING) {
        board->king_squares[side] = INVALID_SQUARE;
    }
}

static void set_piece(Board *board, int square, int piece) {
    int previous = board->sq[square];
    if (previous == piece) return;
    if (previous != EMPTY) {
        remove_piece_square(board, previous, square);
        board->moved &= ~(UINT64_C(1) << square);
    }
    board->sq[square] = piece;
    if (piece != EMPTY) {
        add_piece_square(board, piece, square);
    }
    board->attacked_valid[0] = false;
    board->attacked_valid[1] = false;
}

static void move_piece(Board *board, int from, int to) {
    int piece = board->sq[from];
    set_piece(board, from, EMPTY);
    set_piece(board, to, piece);
    board->moved |= UINT64_C(1) << to;
}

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

/*
 * Build the board's square array and piece indexes from the first four FEN
 * fields. The piece placement is loaded through set_piece so occupancy,
 * piece lists and their square indices, and attack-cache invalidation stay
 * consistent. Evaluation is then initialized once the position metadata is
 * known.
 */
static void board_from_fen(Board *board, const char *fen) {
    memset(board, 0, sizeof(*board));
    board->side_to_move = WHITE;

    char fen_buffer[256];
    snprintf(fen_buffer, sizeof(fen_buffer), "%s", fen);

    char *saveptr = NULL;
    char *placement = strtok_r(fen_buffer, " \t", &saveptr);
    char *side_field = strtok_r(NULL, " \t", &saveptr);
    char *castling_field = strtok_r(NULL, " \t", &saveptr);
    char *en_passant_field = strtok_r(NULL, " \t", &saveptr);
    board->en_passant_square = INVALID_SQUARE;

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
                set_piece(board, rank * BOARD_FILES + file, piece);
            }
            file++;
        }
    }

    if (side_field && strcmp(side_field, "b") == 0) {
        board->side_to_move = BLACK;
    }

    if (castling_field && strcmp(castling_field, "-") != 0) {
        for (const char *right = castling_field; *right; right++) {
            switch (*right) {
                case 'K': board->castling_rights |= WHITE_KINGSIDE_CASTLE; break;
                case 'Q': board->castling_rights |= WHITE_QUEENSIDE_CASTLE; break;
                case 'k': board->castling_rights |= BLACK_KINGSIDE_CASTLE; break;
                case 'q': board->castling_rights |= BLACK_QUEENSIDE_CASTLE; break;
                default: break;
            }
        }
    }

    if (en_passant_field && strcmp(en_passant_field, "-") != 0) {
        board->en_passant_square = square_from_uci(en_passant_field);
    }
    initialize_eval_state(board);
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

static void mark_attack(Board *board, int side, int rank, int file) {
    if (rank >= 0 && rank < BOARD_RANKS &&
        file >= 0 && file < BOARD_FILES) {
        board->attacked[side_index(side)] |=
            UINT64_C(1) << (rank * BOARD_FILES + file);
    }
}

/*
 * Construct one side's attack bitboard and cache it. Sliding pieces mark
 * every square through the first occupied square, since defended friendly
 * blockers and capturable enemy blockers are both attacked.
 */
static void calculate_attacks(Board *board, int side) {
    static const int knight_rank_offsets[8] = {-2, -2, -1, -1, 1, 1, 2, 2};
    static const int knight_file_offsets[8] = {-1, 1, -2, 2, -2, 2, -1, 1};
    static const int direction_rank_offsets[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    static const int direction_file_offsets[8] = {-1, 0, 1, -1, 1, -1, 0, 1};

    board->attacked[side] = 0;
    int color = side == 0 ? WHITE : BLACK;
    for (int type = PAWN; type <= KING; type++) {
        const PieceList *list = &board->pieces[side][type];
        for (int piece = 0; piece < list->count; piece++) {
            int square = list->squares[piece];
            int rank = square / BOARD_FILES;
            int file = square % BOARD_FILES;
            if (type == PAWN) {
                mark_attack(board, color, rank + color, file - 1);
                mark_attack(board, color, rank + color, file + 1);
            } else if (type == KNIGHT) {
                for (int offset = 0; offset < 8; offset++) {
                    mark_attack(board, color,
                                rank + knight_rank_offsets[offset],
                                file + knight_file_offsets[offset]);
                }
            } else if (type == KING) {
                for (int offset = 0; offset < 8; offset++) {
                    if (direction_rank_offsets[offset] != 0 ||
                        direction_file_offsets[offset] != 0) {
                        mark_attack(board, color,
                                    rank + direction_rank_offsets[offset],
                                    file + direction_file_offsets[offset]);
                    }
                }
            } else {
                for (int direction = 0; direction < 8; direction++) {
                    int rank_step = direction_rank_offsets[direction];
                    int file_step = direction_file_offsets[direction];
                    bool diagonal = rank_step != 0 && file_step != 0;
                    if ((type == BISHOP && !diagonal) ||
                        (type == ROOK && diagonal)) continue;
                    int target_rank = rank + rank_step;
                    int target_file = file + file_step;
                    while (target_rank >= 0 && target_rank < BOARD_RANKS &&
                           target_file >= 0 && target_file < BOARD_FILES) {
                        int target = target_rank * BOARD_FILES + target_file;
                        mark_attack(board, color, target_rank, target_file);
                        if (board->sq[target] != EMPTY) break;
                        target_rank += rank_step;
                        target_file += file_step;
                    }
                }
            }
        }
    }
    board->attacked_valid[side] = true;
}

static bool is_square_attacked(Board *board, int square, int attacking_side) {
    int side = side_index(attacking_side);
    if (!board->attacked_valid[side]) calculate_attacks(board, side);
    return square >= 0 && square < BOARD_SQUARES &&
           (board->attacked[side] &
            (UINT64_C(1) << square)) != 0;
}

/*
 * Test attacks without building the cached attack map. For each precomputed
 * ray, the nearest occupied square is selected with a bit scan; only that
 * blocker can attack along the ray, with adjacent kings handled separately.
 */
static bool is_square_attacked_direct(
    const Board *board,
    int square,
    int attacking_side
) {
    static const bool ray_increases_square[8] = {
        false, true, false, true, false, true, false, true
    };

    if (square < 0 || square >= BOARD_SQUARES) return false;

    int rank = square / BOARD_FILES;
    int file = square % BOARD_FILES;
    int pawn_rank = rank - attacking_side;
    if (pawn_rank >= 0 && pawn_rank < BOARD_RANKS) {
        if (file > 0 &&
            board->sq[pawn_rank * BOARD_FILES + file - 1] ==
                attacking_side * PAWN) {
            return true;
        }
        if (file + 1 < BOARD_FILES &&
            board->sq[pawn_rank * BOARD_FILES + file + 1] ==
                attacking_side * PAWN) {
            return true;
        }
    }

    for (int i = 0; i < knight_move_counts[square]; i++) {
        int attacker = knight_moves[square][i];
        if (board->sq[attacker] == attacking_side * KNIGHT) {
            return true;
        }
    }

    uint64_t occupied = board->occupied[0] | board->occupied[1];
    for (int ray = 0; ray < 8; ray++) {
        uint64_t blockers = queen_ray_masks[square][ray] & occupied;
        if (blockers == 0) continue;

        int blocker = ray_increases_square[ray]
            ? __builtin_ctzll(blockers)
            : 63 - __builtin_clzll(blockers);
        int piece = board->sq[blocker];
        int distance = blocker - square;
        if (distance < 0) distance = -distance;
        bool diagonal = ray < 4;
        bool adjacent = diagonal
            ? distance == 7 || distance == 9
            : distance == 1 || distance == BOARD_FILES;
        if (piece == attacking_side * QUEEN ||
            (diagonal && piece == attacking_side * BISHOP) ||
            (!diagonal && piece == attacking_side * ROOK) ||
            (adjacent && piece == attacking_side * KING)) {
            return true;
        }
    }
    return false;
}

static bool square_is_occupied(const Board *board, int square) {
    uint64_t bit = UINT64_C(1) << square;
    return ((board->occupied[0] | board->occupied[1]) & bit) != 0;
}

static bool square_is_occupied_by(const Board *board, int square, int side) {
    return (board->occupied[side_index(side)] &
            (UINT64_C(1) << square)) != 0;
}

/*
 * Add a castle only when its right and original king/rook are present, the
 * intervening squares are empty, and the king's start-through-destination
 * squares are unattacked.
 */
static void add_castling_move(
    Board *board,
    int side,
    bool king_side,
    Move *moves,
    int *move_count
) {
    int home_rank = side == WHITE ? 0 : BOARD_RANKS - 1;
    int king_start = home_rank * BOARD_FILES + CASTLING_KING_FILE;
    int rook_file = king_side ? BOARD_FILES - 1 : 0;
    int rook_start = home_rank * BOARD_FILES + rook_file;
    int king_destination_file =
        king_side ? CASTLING_KINGSIDE_DESTINATION_FILE
                  : CASTLING_QUEENSIDE_DESTINATION_FILE;
    int king_destination =
        home_rank * BOARD_FILES + king_destination_file;
    int castling_right;
    if (side == WHITE) {
        castling_right = king_side
            ? WHITE_KINGSIDE_CASTLE
            : WHITE_QUEENSIDE_CASTLE;
    } else {
        castling_right = king_side
            ? BLACK_KINGSIDE_CASTLE
            : BLACK_QUEENSIDE_CASTLE;
    }

    if ((board->castling_rights & castling_right) == 0 ||
        board->sq[king_start] != side * KING ||
        board->sq[rook_start] != side * ROOK) {
        return;
    }

    int step = king_side ? 1 : -1;
    for (int file = CASTLING_KING_FILE + step;
         file != rook_file;
         file += step) {
        if (square_is_occupied(
                board, home_rank * BOARD_FILES + file)) {
            return;
        }
    }

    /* A king may neither castle out of, through, nor into check. */
    for (int file = CASTLING_KING_FILE;
         file != king_destination_file + step;
         file += step) {
        int square = home_rank * BOARD_FILES + file;
        if (is_square_attacked(board, square, -side)) {
            return;
        }
    }

    moves[(*move_count)++] = (Move){king_start, king_destination, 0};
}

static int add_promotion_moves(Move *moves, int count, int from, int to) {
    static const char promotions[PROMOTION_MOVE_COUNT] = {'q', 'r', 'b', 'n'};
    for (int promotion = 0; promotion < PROMOTION_MOVE_COUNT; promotion++) {
        moves[count++] = (Move){from, to, promotions[promotion]};
    }
    return count;
}

/*
 * Generate pawn pushes, double pushes, captures, en passant, and promotions.
 * The en-passant target is accepted only when the expected opposing pawn is
 * still on the square it would have occupied after its double push.
 */
static int generate_pawn_moves(Board *board, int side, Move *moves, int count) {
    const PieceList *pawns = &board->pieces[side_index(side)][PAWN];
    int start_rank = side == WHITE ? WHITE_PAWN_START_RANK : BLACK_PAWN_START_RANK;
    int promotion_rank =
        side == WHITE ? WHITE_PROMOTION_RANK : BLACK_PROMOTION_RANK;

    for (int i = 0; i < pawns->count; i++) {
        int square = pawns->squares[i];
        int rank = square / BOARD_FILES;
        int file = square % BOARD_FILES;
        int next_rank = rank + side;
        if (next_rank < 0 || next_rank >= BOARD_RANKS) continue;

        int forward_square = next_rank * BOARD_FILES + file;
        if (!square_is_occupied(board, forward_square)) {
            if (next_rank == promotion_rank) {
                count = add_promotion_moves(moves, count, square, forward_square);
            } else {
                moves[count++] = (Move){square, forward_square, 0};
                int double_forward_square =
                    (rank + 2 * side) * BOARD_FILES + file;
                if (rank == start_rank &&
                    !square_is_occupied(board, double_forward_square)) {
                    moves[count++] = (Move){square, double_forward_square, 0};
                }
            }
        }

        for (int file_offset = -1; file_offset <= 1; file_offset += 2) {
            int capture_file = file + file_offset;
            if (capture_file < 0 || capture_file >= BOARD_FILES) continue;
            int capture_square = next_rank * BOARD_FILES + capture_file;
            bool capture = square_is_occupied_by(board, capture_square, -side);
            bool en_passant = !square_is_occupied(board, capture_square) &&
                capture_square == board->en_passant_square &&
                board->sq[capture_square - side * BOARD_FILES] == -side * PAWN;
            if (!capture && !en_passant) continue;

            if (next_rank == promotion_rank) {
                count = add_promotion_moves(moves, count, square, capture_square);
            } else {
                moves[count++] = (Move){square, capture_square, 0};
            }
        }
    }
    return count;
}

static int generate_knight_moves(Board *board, int side, Move *moves, int count) {
    const PieceList *knights = &board->pieces[side_index(side)][KNIGHT];

    for (int i = 0; i < knights->count; i++) {
        int square = knights->squares[i];
        for(int m=0; m<knight_move_counts[square]; m++){
            int target = knight_moves[square][m];
            if (!square_is_occupied_by(board, target, side)) {
                moves[count++] = (Move){square, target, 0};
            }
        }
    }
    return count;
}

/*
 * Generate sliding-piece destinations by clipping each precomputed ray at
 * its nearest blocker. The blocker square remains a destination (unless it
 * contains a friendly piece), while every square beyond it is excluded.
 */
static int generate_sliding_ray_moves(
    const PieceList *pieces,
    const uint64_t ray_masks[BOARD_SQUARES][8],
    int ray_count,
    uint64_t own_pieces,
    uint64_t occupied,
    Move *moves,
    int count
) {
    static const bool ray_increases_square[8] = {
        false, true, false, true, false, true, false, true
    };

    for (int i = 0; i < pieces->count; i++) {
        int square = pieces->squares[i];
        for (int ray = 0; ray < ray_count; ray++) {
            uint64_t ray_mask = ray_masks[square][ray];
            uint64_t blockers = ray_mask & occupied;
            uint64_t targets = ray_mask;

            if (blockers != 0) {
                int blocker = ray_increases_square[ray]
                    ? __builtin_ctzll(blockers)
                    : 63 - __builtin_clzll(blockers);
                if (ray_increases_square[ray]) {
                    uint64_t prefix = blocker == 63
                        ? UINT64_MAX
                        : (UINT64_C(1) << (blocker + 1)) - 1;
                    targets &= prefix;
                } else {
                    targets &= UINT64_MAX << blocker;
                }
            }

            targets &= ~own_pieces;
            while (targets != 0) {
                int target = ray_increases_square[ray]
                    ? __builtin_ctzll(targets)
                    : 63 - __builtin_clzll(targets);
                moves[count++] = (Move){square, target, 0};
                targets ^= UINT64_C(1) << target;
            }
        }
    }
    return count;
}

static int generate_bishop_moves(Board *board, int side, Move *moves, int count) {
    uint64_t own_pieces = board->occupied[side_index(side)];
    uint64_t occupied = board->occupied[0] | board->occupied[1];
    const PieceList *bishops = &board->pieces[side_index(side)][BISHOP];
    return generate_sliding_ray_moves(
        bishops, bishop_ray_masks, 4, own_pieces, occupied, moves, count
    );
}

static int generate_rook_moves(Board *board, int side, Move *moves, int count) {
    uint64_t own_pieces = board->occupied[side_index(side)];
    uint64_t occupied = board->occupied[0] | board->occupied[1];
    const PieceList *rooks = &board->pieces[side_index(side)][ROOK];
    return generate_sliding_ray_moves(
        rooks, rook_ray_masks, 4, own_pieces, occupied, moves, count
    );
}

static int generate_queen_moves(Board *board, int side, Move *moves, int count) {
    uint64_t own_pieces = board->occupied[side_index(side)];
    uint64_t occupied = board->occupied[0] | board->occupied[1];
    const PieceList *queens = &board->pieces[side_index(side)][QUEEN];
    return generate_sliding_ray_moves(
        queens, queen_ray_masks, 8, own_pieces, occupied, moves, count
    );
}

static int generate_king_moves(Board *board, int side, Move *moves, int count) {
    static const int rank_offsets[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    static const int file_offsets[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    const PieceList *kings = &board->pieces[side_index(side)][KING];

    for (int i = 0; i < kings->count; i++) {
        int square = kings->squares[i];
        int rank = square / BOARD_FILES;
        int file = square % BOARD_FILES;
        for (int direction = 0; direction < 8; direction++) {
            int next_rank = rank + rank_offsets[direction];
            int next_file = file + file_offsets[direction];
            if (next_rank < 0 || next_rank >= BOARD_RANKS ||
                next_file < 0 || next_file >= BOARD_FILES) continue;
            int target = next_rank * BOARD_FILES + next_file;
            if (!square_is_occupied_by(board, target, side)) {
                moves[count++] = (Move){square, target, 0};
            }
        }
    }

    add_castling_move(board, side, true, moves, &count);
    add_castling_move(board, side, false, moves, &count);
    return count;
}

/*
 * Assemble pseudo-legal moves in piece-type order. These generators reject
 * friendly-occupied destinations, but check legality is deferred until a
 * candidate is made and the moving side's king is tested.
 */
static int generate_pseudo_legal_moves(Board *board, Move *out) {
    int side = board->side_to_move;
    int count = 0;
    count = generate_pawn_moves(board, side, out, count);
    count = generate_knight_moves(board, side, out, count);
    count = generate_bishop_moves(board, side, out, count);
    count = generate_rook_moves(board, side, out, count);
    count = generate_queen_moves(board, side, out, count);
    return generate_king_moves(board, side, out, count);
}

static void clear_rook_castling_right(int *castling_rights, int square) {
    switch (square) {
        case WHITE_QUEENSIDE_ROOK_SQUARE:
            *castling_rights &= ~WHITE_QUEENSIDE_CASTLE;
            break;
        case WHITE_KINGSIDE_ROOK_SQUARE:
            *castling_rights &= ~WHITE_KINGSIDE_CASTLE;
            break;
        case BLACK_QUEENSIDE_ROOK_SQUARE:
            *castling_rights &= ~BLACK_QUEENSIDE_CASTLE;
            break;
        case BLACK_KINGSIDE_ROOK_SQUARE:
            *castling_rights &= ~BLACK_KINGSIDE_CASTLE;
            break;
        default:
            break;
    }
}

static bool is_castling_move(Move move, int moving_piece) {
    return (moving_piece == WHITE * KING ||
            moving_piece == BLACK * KING) &&
           (move.to - move.from == 2 || move.from - move.to == 2);
}

static void move_castling_rook(Board *board, Move move, int side, bool undo) {
    bool king_side = move.to > move.from;
    int home_rank = side == WHITE ? 0 : BOARD_RANKS - 1;
    int rook_from_file = king_side ? BOARD_FILES - 1 : 0;
    int rook_to_file = king_side
        ? CASTLING_KINGSIDE_ROOK_DESTINATION_FILE
        : CASTLING_QUEENSIDE_ROOK_DESTINATION_FILE;
    int rook_from = home_rank * BOARD_FILES + rook_from_file;
    int rook_to = home_rank * BOARD_FILES + rook_to_file;
    int source = undo ? rook_to : rook_from;
    int destination = undo ? rook_from : rook_to;
    move_piece(board, source, destination);
}

/*
 * Apply a pseudo-legal move and return everything needed to restore the
 * position. Board contents and evaluation are updated incrementally; compact
 * state (including caches) is snapshotted so search can undo exactly.
 */
static UndoInfo make_move(Board *board, Move move) {
    int moving_piece = board->sq[move.from];
    int moving_side = board->side_to_move;
    int captured_square = move.to;
    bool is_en_passant =
        moving_piece == moving_side * PAWN &&
        move.to == board->en_passant_square &&
        board->sq[move.to] == EMPTY &&
        move.from % BOARD_FILES != move.to % BOARD_FILES;
    if (is_en_passant) {
        captured_square = move.to - moving_side * BOARD_FILES;
    }

    UndoInfo undo = {
        .move = move,
        .captured = board->sq[captured_square],
        .captured_square = captured_square,
        .prev_stm = moving_side,
        .prev_castling_rights = board->castling_rights,
        .prev_en_passant_square = board->en_passant_square,
        .prev_eval = board->eval,
        .prev_attacked = {board->attacked[0], board->attacked[1]},
        .prev_moved = board->moved,
        .prev_attacked_valid = {
            board->attacked_valid[0], board->attacked_valid[1]
        },
        .valid = true
    };
    int placed_piece = moving_piece;
    if (move.promo) {
        switch (move.promo) {
            case 'q': placed_piece = moving_side * QUEEN; break;
            case 'r': placed_piece = moving_side * ROOK; break;
            case 'b': placed_piece = moving_side * BISHOP; break;
            case 'n': placed_piece = moving_side * KNIGHT; break;
            default: break;
        }
    }

    if (moving_piece == moving_side * KING) {
        int side_castling_rights = moving_side == WHITE
            ? WHITE_KINGSIDE_CASTLE | WHITE_QUEENSIDE_CASTLE
            : BLACK_KINGSIDE_CASTLE | BLACK_QUEENSIDE_CASTLE;
        board->castling_rights &= ~side_castling_rights;
    } else if (moving_piece == moving_side * ROOK) {
        clear_rook_castling_right(&board->castling_rights, move.from);
    }
    if (undo.captured == -moving_side * ROOK) {
        clear_rook_castling_right(&board->castling_rights, captured_square);
    }

    change_eval_piece(board, moving_piece, -1);
    if (undo.captured != EMPTY) {
        change_eval_piece(board, undo.captured, -1);
    }

    board->en_passant_square = INVALID_SQUARE;
    if (moving_piece == moving_side * PAWN &&
        (move.to - move.from == 2 * BOARD_FILES ||
         move.from - move.to == 2 * BOARD_FILES)) {
        board->en_passant_square = (move.from + move.to) / 2;
    }

    if (is_castling_move(move, moving_piece)) {
        int home_rank = moving_side == WHITE ? 0 : BOARD_RANKS - 1;
        int rook_from_file = move.to > move.from ? BOARD_FILES - 1 : 0;
        int rook_from = home_rank * BOARD_FILES + rook_from_file;
        int rook_piece = board->sq[rook_from];
        change_eval_piece(board, rook_piece, -1);
        change_eval_piece(board, rook_piece, 1);
        move_castling_rook(board, move, moving_side, false);
    }
    set_piece(board, captured_square, EMPTY);
    move_piece(board, move.from, move.to);
    if (placed_piece != moving_piece) {
        set_piece(board, move.to, placed_piece);
        board->moved |= UINT64_C(1) << move.to;
    }
    change_eval_piece(board, placed_piece, 1);
    if (undo.captured != EMPTY || move.promo) {
        board->eval.endgame = eval_is_endgame(&board->eval);
    }
    board->side_to_move = -board->side_to_move;
    return undo;
}

/*
 * Restore a position changed by make_move. Rather than reverse every
 * incremental evaluation and metadata update, restore the saved state after
 * putting the moved, promoted, castling, and captured pieces back in place.
 */
static void unmake_move(Board *board, UndoInfo undo) {
    if (!undo.valid) return;
    board->side_to_move = undo.prev_stm;
    int moving_piece = board->sq[undo.move.to];
    if (is_castling_move(undo.move, moving_piece)) {
        move_castling_rook(board, undo.move, undo.prev_stm, true);
    }
    if (undo.move.promo) {
        moving_piece = (moving_piece > EMPTY ? WHITE : BLACK) * PAWN;
    }
    set_piece(board, undo.move.to,
              undo.captured_square == undo.move.to ? undo.captured : EMPTY);
    set_piece(board, undo.move.from, moving_piece);
    if (undo.captured_square != undo.move.to) {
        set_piece(board, undo.captured_square, undo.captured);
    }
    board->castling_rights = undo.prev_castling_rights;
    board->en_passant_square = undo.prev_en_passant_square;
    board->eval = undo.prev_eval;
    board->moved = undo.prev_moved;
    board->attacked[0] = undo.prev_attacked[0];
    board->attacked[1] = undo.prev_attacked[1];
    board->attacked_valid[0] = undo.prev_attacked_valid[0];
    board->attacked_valid[1] = undo.prev_attacked_valid[1];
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

static char piece_to_char(int piece) {
    static const char piece_symbols[] = " pnbrqk";
    int piece_type = piece < EMPTY ? -piece : piece;
    if (piece_type > KING) return '?';

    char symbol = piece_symbols[piece_type];
    if (piece > EMPTY) {
        symbol = (char)(symbol - ('a' - 'A'));
    }
    return symbol;
}

/*
 * Reconstruct the requested game position from its start FEN and UCI move
 * list, then render the resulting squares as an ASCII board.
 */
void print_board_ascii(const GameState *game) {
    Board board;
    board_from_fen(&board, game->use_startpos ? START_FEN : game->start_fen);
    for (int move_index = 0; move_index < game->move_count; move_index++) {
        apply_uci_move_str(&board, game->moves[move_index]);
    }

    printf("  +---+---+---+---+---+---+---+---+\n");
    for (int rank = BOARD_RANKS - 1; rank >= 0; rank--) {
        printf("%d |", rank + 1);
        for (int file = 0; file < BOARD_FILES; file++) {
            int square = rank * BOARD_FILES + file;
            printf(" %c |", piece_to_char(board.sq[square]));
        }
        printf("\n  +---+---+---+---+---+---+---+---+\n");
    }
    printf("    a   b   c   d   e   f   g   h\n");
}

static int find_king_square(const Board *board, int side) {
    return board->king_squares[side_index(side)];
}

static bool is_king_attacked_at(
    Board *board,
    int side_defending,
    int king_square
) {
    return king_square == INVALID_SQUARE ||
           is_square_attacked_direct(board, king_square, -side_defending);
}

static bool is_king_attacked(Board *board, int side_defending) {
    return is_king_attacked_at(
        board, side_defending, find_king_square(board, side_defending)
    );
}

static int king_square_after_move(int king_square, int side, int moving_piece, Move move) {
    return moving_piece == side * KING ? move.to : king_square;
}

static const int8_t (*piece_square_tables(void))[BOARD_SQUARES] {
    static const int8_t tables[KING + 1][BOARD_SQUARES] = {
        /* Pawn table keeps file centralization; advancement is scored separately. */
        [PAWN] = {
             0,  5, 10, 15, 15, 10,  5,  0,
             0,  5, 10, 15, 15, 10,  5,  0,
             0,  5, 10, 15, 15, 10,  5,  0,
             0,  5, 10, 15, 15, 10,  5,  0,
             0,  5, 10, 15, 15, 10,  5,  0,
             0,  5, 10, 15, 15, 10,  5,  0,
             0,  5, 10, 15, 15, 10,  5,  0,
             0,  5, 10, 15, 15, 10,  5,  0
        },
        [KNIGHT] = {
           -50,-40,-30,-30,-30,-30,-40,-50,
           -40,-20,  0,  0,  0,  0,-20,-40,
           -30,  0, 10, 15, 15, 10,  0,-30,
           -30,  5, 15, 20, 20, 15,  5,-30,
           -30,  0, 15, 20, 20, 15,  0,-30,
           -30,  5, 10, 15, 15, 10,  5,-30,
           -40,-20,  0,  5,  5,  0,-20,-40,
           -50,-40,-30,-30,-30,-30,-40,-50
        },
        [BISHOP] = {
           -20,-10,-10,-10,-10,-10,-10,-20,
           -10,  0,  0,  0,  0,  0,  0,-10,
           -10,  0,  5, 10, 10,  5,  0,-10,
           -10,  5,  5, 10, 10,  5,  5,-10,
           -10,  0, 10, 10, 10, 10,  0,-10,
           -10, 10, 10, 10, 10, 10, 10,-10,
           -10,  5,  0,  0,  0,  0,  5,-10,
           -20,-10,-10,-10,-10,-10,-10,-20
        },
        [ROOK] = {
             0,  0,  0,  0,  0,  0,  0,  0,
             5, 10, 10, 10, 10, 10, 10,  5,
            -5,  0,  0,  0,  0,  0,  0, -5,
            -5,  0,  0,  0,  0,  0,  0, -5,
            -5,  0,  0,  0,  0,  0,  0, -5,
            -5,  0,  0,  0,  0,  0,  0, -5,
            -5,  0,  0,  0,  0,  0,  0, -5,
             0,  0,  0,  5,  5,  0,  0,  0
        },
        [QUEEN] = {
           -20,-10,-10, -5, -5,-10,-10,-20,
           -10,  0,  0,  0,  0,  0,  0,-10,
           -10,  0,  5,  5,  5,  5,  0,-10,
            -5,  0,  5,  5,  5,  5,  0, -5,
             0,  0,  5,  5,  5,  5,  0, -5,
           -10,  5,  5,  5,  5,  5,  0,-10,
           -10,  0,  5,  0,  0,  0,  0,-10,
           -20,-10,-10, -5, -5,-10,-10,-20
        },
        [KING] = {
           -30,-40,-40,-50,-50,-40,-40,-30,
           -30,-40,-40,-50,-50,-40,-40,-30,
           -30,-40,-40,-50,-50,-40,-40,-30,
           -30,-40,-40,-50,-50,-40,-40,-30,
           -20,-30,-30,-40,-40,-30,-30,-20,
           -10,-20,-20,-20,-20,-20,-20,-10,
            20, 20,  0,  0,  0,  0, 20, 20,
            20, 30, 10,  0,  0, 10, 30, 20
        }
    };
    return tables;
}

static const int8_t king_endgame_table[BOARD_SQUARES] = {
        -50,-40,-30,-20,-20,-30,-40,-50,
        -30,-20,-10,  0,  0,-10,-20,-30,
        -30,-10, 20, 30, 30, 20,-10,-30,
        -30,-10, 30, 40, 40, 30,-10,-30,
        -30,-10, 30, 40, 40, 30,-10,-30,
        -30,-10, 20, 30, 30, 20,-10,-30,
        -30,-30,  0,  0,  0,  0,-30,-30,
        -50,-30,-30,-30,-30,-30,-30,-50
};

/*
 * Apply or remove one piece's material contribution and update the counts
 * used to choose the game phase. Positional table values are read from the
 * current piece lists in evaluate_stm().
 */
static void change_eval_piece(Board *board, int piece, int delta) {
    if (piece == EMPTY) return;

    int piece_side = piece > EMPTY ? WHITE : BLACK;
    int side_index = piece_side == WHITE ? 0 : 1;
    int sign = piece_side * delta;
    int piece_type = piece > EMPTY ? piece : -piece;
    board->eval.score += sign * piece_value(piece);

    if (piece_type == KING) {
        return;
    }

    if (piece_type == QUEEN) board->eval.queen_counts[side_index] += delta;
    if (piece_type == ROOK) board->eval.rook_counts[side_index] += delta;
    if (piece_type == KNIGHT || piece_type == BISHOP) {
        board->eval.minor_counts[side_index] += delta;
    }
}

/*
 * Treat positions without queens as endgames; with queens present, remain in
 * the middlegame if either side also has a rook or at least two minor pieces.
 */
static bool eval_is_endgame(const EvalState *eval) {
    if (eval->queen_counts[0] == 0 && eval->queen_counts[1] == 0) {
        return true;
    }
    for (int side = 0; side < 2; side++) {
        if (eval->queen_counts[side] > 0 &&
            (eval->rook_counts[side] > 0 || eval->minor_counts[side] > 1)) {
            return false;
        }
    }
    return true;
}

/*
 * Rebuild material and piece counts from the board after position loading.
 * The phase flag is derived from those counts; positional table values are
 * evaluated from the current piece lists on demand.
 */
static void initialize_eval_state(Board *board) {
    memset(&board->eval, 0, sizeof(board->eval));
    for (int side = 0; side < 2; side++) {
        const PieceList *kings = &board->pieces[side][KING];
        board->king_squares[side] =
            kings->count > 0 ? kings->squares[0] : INVALID_SQUARE;
    }
    for (int square = 0; square < BOARD_SQUARES; square++) {
        change_eval_piece(board, board->sq[square], 1);
    }
    board->eval.endgame = eval_is_endgame(&board->eval);
}

static int pawn_structure_score(const Board *board, int side) {
    static const int passed_pawn_bonus[BOARD_RANKS] = {
        0, 0, 5, 10, 20, 35, 60, 0
    };
    int side_id = side_index(side);
    int file_counts[BOARD_FILES] = {0};
    const PieceList *pawns = &board->pieces[side_id][PAWN];
    const PieceList *enemy_pawns =
        &board->pieces[side_index(-side)][PAWN];

    for (int i = 0; i < pawns->count; i++) {
        file_counts[pawns->squares[i] % BOARD_FILES]++;
    }

    int score = 0;
    for (int file = 0; file < BOARD_FILES; file++) {
        if (file_counts[file] > 1) {
            score -= (file_counts[file] - 1) * DOUBLED_PAWN_PENALTY;
        }
    }

    for (int i = 0; i < pawns->count; i++) {
        int square = pawns->squares[i];
        int rank = square / BOARD_FILES;
        int file = square % BOARD_FILES;
        int advance = side == WHITE ? rank : BOARD_RANKS - 1 - rank;
        bool isolated =
            (file == 0 || file_counts[file - 1] == 0) &&
            (file == BOARD_FILES - 1 || file_counts[file + 1] == 0);
        if (isolated) {
            score -= ISOLATED_PAWN_PENALTY;
        }

        bool passed = true;
        for (int enemy_index = 0;
             enemy_index < enemy_pawns->count;
             enemy_index++) {
            int enemy_square = enemy_pawns->squares[enemy_index];
            int enemy_rank = enemy_square / BOARD_FILES;
            int enemy_file = enemy_square % BOARD_FILES;
            int file_distance = enemy_file - file;
            if (file_distance < 0) file_distance = -file_distance;
            bool enemy_is_ahead = side == WHITE
                ? enemy_rank > rank
                : enemy_rank < rank;
            if (file_distance <= 1 && enemy_is_ahead) {
                passed = false;
                break;
            }
        }
        if (passed) {
            score += passed_pawn_bonus[advance];
        }
    }

    return score;
}

/*
 * Return the material and piece-square score from the side-to-move
 * perspective. Non-king tables use each piece's current square; king
 * placement uses the middlegame or endgame table selected by the current
 * phase. Pawn structure is scored from the current pawn lists.
 */
static int evaluate_stm(const Board *board) {
    int score = board->eval.score * board->side_to_move;
    for (int side = 0; side < 2; side++) {
        int piece_side = side == 0 ? WHITE : BLACK;
        int sign = piece_side == board->side_to_move ? 1 : -1;
        for (int type = PAWN; type < KING; type++) {
            const PieceList *pieces = &board->pieces[side][type];
            for (int i = 0; i < pieces->count; i++) {
                int square = pieces->squares[i];
                int table_square =
                    piece_side == WHITE ? square ^ 56 : square;
                score += sign * piece_square_tables()[type][table_square];
            }
        }
        /* paired piece bonus/penalties */
        if(board->pieces[side][BISHOP].count >= 2) score += sign * 20;
        if(board->pieces[side][ROOK].count >= 2) score -= sign * 10;
        /* small penalty for knights when board gets less crowded */
        score -= sign * board->pieces[side][KNIGHT].count * (8 - board->pieces[side][PAWN].count) * 4;
        score += sign * pawn_structure_score(board, piece_side);
    }

    for (int side = 0; side < 2; side++) {
        int king_square = board->king_squares[side];
        if (king_square == INVALID_SQUARE) continue;
        int piece_side = side == 0 ? WHITE : BLACK;
        int sign = piece_side == board->side_to_move ? 1 : -1;
        int table_square = piece_side == WHITE ? king_square ^ 56 : king_square;
        int king_value = board->eval.endgame
            ? king_endgame_table[table_square]
            : piece_square_tables()[KING][table_square];
        score += sign * king_value;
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

static void insert_scored_move(
    Move *ordered,
    int *ordered_scores,
    int *ordered_count,
    int group_start,
    Move move,
    int score
) {
    int insert = *ordered_count;
    while (insert > group_start && ordered_scores[insert - 1] < score) {
        ordered[insert] = ordered[insert - 1];
        ordered_scores[insert] = ordered_scores[insert - 1];
        insert--;
    }
    ordered[insert] = move;
    ordered_scores[insert] = score;
    (*ordered_count)++;
}

static void append_scored_group(
    const Move *moves,
    const int *scores,
    int count,
    int pv_index,
    bool positive,
    Move *ordered,
    int *ordered_scores,
    int *ordered_count
) {
    int group_start = *ordered_count;
    for (int i = 0; i < count; i++) {
        if (i == pv_index ||
            (positive ? scores[i] <= 0 : scores[i] >= 0)) {
            continue;
        }
        insert_scored_move(ordered, ordered_scores, ordered_count,
                           group_start, moves[i], scores[i]);
    }
}

/*
 * Prioritize the PV move and sort scored captures, while keeping equal-score
 * captures stable and leaving quiet moves in their generated order.
 */
static void order_moves(
    const Board *board,
    Move *moves,
    int count,
    Move pv_move
) {
    if (count < 2) return;

    int scores[MAX_MOVES];
    int pv_index = -1;
    for (int i = 0; i < count; i++) {
        if (moves_equal(moves[i], pv_move)) {
            scores[i] = PV_MOVE_PRIORITY;
            pv_index = i;
        } else {
            int victim = board->sq[moves[i].to];
            int attacker = board->sq[moves[i].from];
            scores[i] = victim != EMPTY
                ? (CAPTURE_SCORE_SCALE * piece_value(victim) -
                   piece_value(attacker))
                : 0;
        }
    }

    Move ordered[MAX_MOVES];
    int ordered_scores[MAX_MOVES];
    int ordered_count = 0;
    if (pv_index >= 0) {
        ordered[ordered_count] = moves[pv_index];
        ordered_scores[ordered_count++] = scores[pv_index];
    }

    append_scored_group(moves, scores, count, pv_index, true,
                        ordered, ordered_scores, &ordered_count);
    for (int i = 0; i < count; i++) {
        if (i == pv_index || scores[i] != 0) continue;
        ordered[ordered_count] = moves[i];
        ordered_scores[ordered_count++] = scores[i];
    }
    append_scored_group(moves, scores, count, pv_index, false,
                        ordered, ordered_scores, &ordered_count);
    memcpy(moves, ordered, (size_t)count * sizeof(*moves));
}

/*
 * Search a position from the side-to-move perspective using negamax and
 * alpha-beta bounds. Moves are generated pseudo-legally and filtered by
 * making them and checking the king; terminal checkmates include ply distance
 * so the search prefers faster wins and delays losses.
 */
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

    if (ctx->has_node_limit && board->nodes >= ctx->node_limit) {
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
    int moving_side = board->side_to_move;
    int king_square = find_king_square(board, moving_side);

    for (int i = 0; i < pseudo_move_count; i++) {
        int moving_piece = board->sq[pseudo[i].from];
        int next_king_square = king_square_after_move(
            king_square, moving_side, moving_piece, pseudo[i]
        );
        UndoInfo undo = make_move(board, pseudo[i]);
        if (is_king_attacked_at(board, moving_side, next_king_square)) {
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

/*
 * Search every legal root move at one depth, ordering the prior iteration's
 * best move first. Alpha-beta bounds are shared across root moves; results
 * are returned only after the iteration completes, allowing callers to keep
 * the last fully searched move if this iteration is interrupted.
 */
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
    int moving_side = board->side_to_move;
    int king_square = find_king_square(board, moving_side);

    for (int i = 0; i < pseudo_move_count; i++) {
        if (should_stop(stop_flag)) {
            ctx->aborted = true;
            return;
        }

        int moving_piece = board->sq[pseudo[i].from];
        int next_king_square = king_square_after_move(
            king_square, moving_side, moving_piece, pseudo[i]
        );
        UndoInfo undo = make_move(board, pseudo[i]);
        if (is_king_attacked_at(board, moving_side, next_king_square)) {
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

/*
 * Rebuild the current game position, find a legal fallback, then deepen the
 * root search one ply at a time. Only completed iterations replace the
 * reported best move, so stop requests or node limits cannot discard a
 * usable result; optional UCI info and metrics use the accumulated node/time
 * counters.
 */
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
        int moving_side = board.side_to_move;
        int king_square = find_king_square(&board, moving_side);
        for (int i = 0; i < pseudo_move_count; i++) {
            int moving_piece = board.sq[pseudo[i].from];
            int next_king_square = king_square_after_move(
                king_square, moving_side, moving_piece, pseudo[i]
            );
            UndoInfo undo = make_move(&board, pseudo[i]);
            bool illegal = is_king_attacked_at(
                &board, moving_side, next_king_square
            );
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
            .best_move = completed_best,
            .node_limit = limits->nodes,
            .has_node_limit = limits->has_node_limit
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
