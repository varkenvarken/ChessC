#ifndef CHESS_TYPES_H
#define CHESS_TYPES_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#define MAX_CMD_LEN 8192
#define MAX_MOVE_LEN 16
#define MAX_GAME_MOVES 1024
#define MAX_MOVES 400
#define INF_SCORE 100000
#define MATE_SCORE 90000

#define BOARD_FILES 8
#define BOARD_RANKS 8
#define BOARD_SQUARES (BOARD_FILES * BOARD_RANKS)
#define PIECE_LIST_CAPACITY 10

typedef enum {
    EMPTY = 0,
    PAWN = 1,
    KNIGHT = 2,
    BISHOP = 3,
    ROOK = 4,
    QUEEN = 5,
    KING = 6
} PieceType;

typedef enum {
    BLACK = -1,
    WHITE = 1
} Side;

typedef enum {
    NO_CASTLING = 0,
    WHITE_KINGSIDE_CASTLE = 1 << 0,
    WHITE_QUEENSIDE_CASTLE = 1 << 1,
    BLACK_KINGSIDE_CASTLE = 1 << 2,
    BLACK_QUEENSIDE_CASTLE = 1 << 3
} CastlingRight;

#define START_FEN "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"

typedef struct {
    int from;
    int to;
    char promo;
} Move;

typedef struct {
    int score;
    int queen_counts[2];
    int rook_counts[2];
    int minor_counts[2];
    bool endgame;
} EvalState;

typedef struct {
    uint8_t count;
    uint8_t squares[PIECE_LIST_CAPACITY];
} PieceList;

typedef struct {
    int sq[BOARD_SQUARES];
    PieceList pieces[2][KING + 1];
    uint8_t piece_list_index[BOARD_SQUARES];
    int king_squares[2];
    uint64_t occupied[2];
    uint64_t attacked[2];
    uint64_t moved;
    bool attacked_valid[2];
    int side_to_move;
    int castling_rights;
    int en_passant_square;
    uint64_t nodes;
    EvalState eval;
} Board;

typedef struct {
    Move move;
    int captured;
    int captured_square;
    int prev_stm;
    int prev_castling_rights;
    int prev_en_passant_square;
    EvalState prev_eval;
    uint64_t prev_attacked[2];
    uint64_t prev_moved;
    bool prev_attacked_valid[2];
    bool valid;
} UndoInfo;

typedef struct {
    char start_fen[256];
    bool use_startpos;
    char moves[MAX_GAME_MOVES][MAX_MOVE_LEN];
    int move_count;
    bool white_to_move;
} GameState;

typedef struct {
    int depth;
    int movetime_ms;
    int wtime_ms;
    int btime_ms;
    int winc_ms;
    int binc_ms;
    uint64_t nodes;
    bool has_node_limit;
    bool infinite;
} SearchLimits;

typedef struct {
    pthread_mutex_t mtx;
    pthread_cond_t cv;
    pthread_t search_thread;
    pthread_t timer_thread;

    bool has_search_thread;
    bool has_timer_thread;
    bool search_active;
    bool timer_active;
    bool bestmove_printed;
    bool quitting;

    int deadline_ms;
    atomic_bool stop_flag;

    GameState game;
    SearchLimits limits;
} EngineRuntime;

typedef struct {
    bool aborted;
    int score;
    Move best_move;
    uint64_t node_limit;
    bool has_node_limit;
} SearchContext;

#endif
