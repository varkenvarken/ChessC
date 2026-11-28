#ifndef NEGAMAX_H
#define NEGAMAX_H

#include "chess_types.h"

#include <stddef.h>

void search_best_move(
    const GameState *game,
    const SearchLimits *limits,
    const atomic_bool *stop_flag,
    char *out_bestmove,
    size_t out_size
);

void print_board_ascii(const GameState *game);

/* Run a fixed-depth search and optionally return its cumulative search nodes
 * and elapsed wall-clock nanoseconds. Set report_info false for benchmarks. */
void search_best_move_with_metrics(
    const GameState *game,
    const SearchLimits *limits,
    const atomic_bool *stop_flag,
    char *out_bestmove,
    size_t out_size,
    uint64_t *out_nodes,
    uint64_t *out_elapsed_ns,
    bool report_info
);

#endif
