#include "opening_book.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_BOOK_MOVES 256

typedef struct {
    char (*moves)[MAX_MOVE_LEN];
    size_t move_count;
} OpeningLine;

struct OpeningBook {
    OpeningLine *lines;
    size_t line_count;
};

static void opening_book_clear(OpeningBook *book) {
    for (size_t i = 0; i < book->line_count; i++) {
        free(book->lines[i].moves);
    }
    free(book->lines);
    book->lines = NULL;
    book->line_count = 0;
}

static bool is_uci_move_token(const char *move) {
    size_t len = strlen(move);
    if (len != 4 && len != 5) return false;
    if (move[0] < 'a' || move[0] > 'h' ||
        move[1] < '1' || move[1] > '8' ||
        move[2] < 'a' || move[2] > 'h' ||
        move[3] < '1' || move[3] > '8') {
        return false;
    }
    return len == 4 || move[4] == 'q' || move[4] == 'r' ||
           move[4] == 'b' || move[4] == 'n';
}

OpeningBook *opening_book_load(const char *path) {
    FILE *file = fopen(path, "r");
    if (!file) {
        fprintf(stderr, "error: cannot open opening book '%s': %s\n",
                path, strerror(errno));
        return NULL;
    }

    OpeningBook *book = calloc(1, sizeof(*book));
    if (!book) {
        fprintf(stderr, "error: out of memory loading opening book '%s'\n", path);
        fclose(file);
        return NULL;
    }

    char line[MAX_CMD_LEN];
    size_t line_number = 0;
    bool success = true;
    while (fgets(line, sizeof(line), file)) {
        line_number++;
        char *moves_start = line;
        while (isspace((unsigned char)*moves_start)) moves_start++;
        if (*moves_start == '\0' || *moves_start == '#') continue;

        char *colon = strchr(moves_start, ':');
        if (colon) moves_start = colon + 1;

        char parsed_moves[MAX_BOOK_MOVES][MAX_MOVE_LEN];
        size_t move_count = 0;
        char *saveptr = NULL;
        for (char *token = strtok_r(moves_start, " \t\r\n", &saveptr);
             token;
             token = strtok_r(NULL, " \t\r\n", &saveptr)) {
            if (move_count == MAX_BOOK_MOVES || !is_uci_move_token(token)) {
                fprintf(stderr, "error: invalid opening book entry at %s:%zu\n",
                        path, line_number);
                success = false;
                break;
            }
            snprintf(parsed_moves[move_count], MAX_MOVE_LEN, "%s", token);
            move_count++;
        }
        if (!success) break;
        if (move_count == 0) continue;

        OpeningLine *new_lines = realloc(
            book->lines, (book->line_count + 1) * sizeof(*book->lines));
        if (!new_lines) {
            fprintf(stderr, "error: out of memory loading opening book '%s'\n", path);
            success = false;
            break;
        }
        book->lines = new_lines;
        OpeningLine *entry = &book->lines[book->line_count];
        entry->moves = malloc(move_count * sizeof(*entry->moves));
        if (!entry->moves) {
            fprintf(stderr, "error: out of memory loading opening book '%s'\n", path);
            success = false;
            break;
        }
        memcpy(entry->moves, parsed_moves, move_count * sizeof(*entry->moves));
        entry->move_count = move_count;
        book->line_count++;
    }
    if (ferror(file)) {
        fprintf(stderr, "error: failed reading opening book '%s'\n", path);
        success = false;
    }
    fclose(file);
    if (!success) {
        opening_book_free(book);
        return NULL;
    }
    return book;
}

void opening_book_free(OpeningBook *book) {
    if (!book) return;
    opening_book_clear(book);
    free(book);
}

bool opening_book_find_move(
    const OpeningBook *book,
    const GameState *game,
    char *out_move,
    size_t out_size
) {
    if (!game->use_startpos || game->move_count < 0) return false;
    size_t played_count = (size_t)game->move_count;
    for (size_t i = 0; i < book->line_count; i++) {
        const OpeningLine *line = &book->lines[i];
        if (played_count >= line->move_count) continue;
        bool matches = true;
        for (size_t j = 0; j < played_count; j++) {
            if (strcmp(game->moves[j], line->moves[j]) != 0) {
                matches = false;
                break;
            }
        }
        if (matches) {
            snprintf(out_move, out_size, "%s", line->moves[played_count]);
            return true;
        }
    }
    return false;
}

static bool executable_path(const char *argv0, char *path, size_t path_size) {
    if (strchr(argv0, '/')) {
        int written = snprintf(path, path_size, "%s", argv0);
        return written >= 0 && (size_t)written < path_size;
    }

    const char *search_path = getenv("PATH");
    if (!search_path) return false;
    const char *directory = search_path;
    while (true) {
        const char *separator = strchr(directory, ':');
        size_t directory_len = separator
            ? (size_t)(separator - directory)
            : strlen(directory);
        const char *directory_name = directory_len == 0 ? "." : directory;
        if (directory_len == 0) directory_len = 1;
        char candidate[MAX_CMD_LEN];
        int written = snprintf(candidate, sizeof(candidate), "%.*s/%s",
                               (int)directory_len, directory_name, argv0);
        if (written >= 0 && (size_t)written < sizeof(candidate) &&
            access(candidate, X_OK) == 0) {
            written = snprintf(path, path_size, "%s", candidate);
            return written >= 0 && (size_t)written < path_size;
        }
        if (!separator) break;
        directory = separator + 1;
    }
    return false;
}

bool opening_book_default_path(const char *argv0, char *path, size_t path_size) {
    char executable[MAX_CMD_LEN];
    if (!executable_path(argv0, executable, sizeof(executable))) return false;

    char *last_slash = strrchr(executable, '/');
    const char *directory = ".";
    size_t directory_len = 1;
    if (last_slash) {
        directory = executable;
        directory_len = (size_t)(last_slash - executable);
        if (directory_len == 0) directory_len = 1;
    }
    int written = snprintf(path, path_size, "%.*s/opening_book.txt",
                           (int)directory_len, directory);
    return written >= 0 && (size_t)written < path_size;
}

bool opening_book_parse_args(int argc, char **argv, const char **path) {
    *path = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--openingbook") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                fprintf(stderr, "error: --openingbook requires a file path\n");
                return false;
            }
            *path = argv[++i];
        } else if (strncmp(argv[i], "--openingbook=", 14) == 0) {
            if (argv[i][14] == '\0') {
                fprintf(stderr, "error: --openingbook requires a file path\n");
                return false;
            }
            *path = argv[i] + 14;
        } else {
            fprintf(stderr, "error: unknown argument '%s'\n", argv[i]);
            return false;
        }
    }
    return true;
}
