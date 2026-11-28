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

#endif
