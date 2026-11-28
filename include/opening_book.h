#ifndef OPENING_BOOK_H
#define OPENING_BOOK_H

#include "chess_types.h"

#include <stddef.h>

typedef struct OpeningBook OpeningBook;

OpeningBook *opening_book_load(const char *path);
void opening_book_free(OpeningBook *book);
bool opening_book_find_move(
    const OpeningBook *book,
    const GameState *game,
    char *out_move,
    size_t out_size
);
bool opening_book_default_path(const char *argv0, char *path, size_t path_size);
bool opening_book_parse_args(int argc, char **argv, const char **path);

#endif
