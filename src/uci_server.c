#include "negamax.h"
#include "opening_book.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int now_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static int compute_deadline_ms(const GameState *game, const SearchLimits *limits) {
    if (limits->infinite) {
        return 0;
    }
    if (limits->movetime_ms > 0) {
        int budget = limits->movetime_ms > 5 ? limits->movetime_ms - 5 : limits->movetime_ms;
        return now_monotonic_ms() + budget;
    }

    int rem_ms = game->white_to_move ? limits->wtime_ms : limits->btime_ms;
    int inc_ms = game->white_to_move ? limits->winc_ms : limits->binc_ms;
    if (rem_ms > 0) {
        int budget = (rem_ms / 25) + ((inc_ms * 3) / 4);
        int max_cap = rem_ms / 2;
        if (max_cap < 1) max_cap = 1;
        if (budget > max_cap) budget = max_cap;
        if (budget < 10) budget = 10;
        return now_monotonic_ms() + budget;
    }

    return 0;
}

/* =========================================================================
 * ENGINE STATE, TIMER & WORKER THREADS
 * ========================================================================= */

static void engine_new_game(GameState *game) {
    memset(game, 0, sizeof(*game));
    game->use_startpos = true;
    game->white_to_move = true;
}

static bool infer_white_to_move(const GameState *game) {
    bool white_turn = true;
    if (!game->use_startpos && game->start_fen[0] != '\0') {
        char fen_copy[256];
        snprintf(fen_copy, sizeof(fen_copy), "%s", game->start_fen);
        char *saveptr = NULL;
        (void)strtok_r(fen_copy, " ", &saveptr);
        char *side_part = strtok_r(NULL, " ", &saveptr);
        if (side_part && strcmp(side_part, "b") == 0) {
            white_turn = false;
        }
    }
    if (game->move_count % 2 != 0) {
        white_turn = !white_turn;
    }
    return white_turn;
}

static void request_stop_locked(EngineRuntime *rt) {
    atomic_store_explicit(&rt->stop_flag, true, memory_order_release);
    pthread_cond_broadcast(&rt->cv);
}

static void *timer_thread_main(void *arg) {
    EngineRuntime *rt = (EngineRuntime *)arg;

    pthread_mutex_lock(&rt->mtx);
    while (rt->timer_active && !rt->quitting) {
        if (rt->deadline_ms > 0) {
            int remaining = rt->deadline_ms - now_monotonic_ms();
            if (remaining <= 0) {
                request_stop_locked(rt);
                break;
            }
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            long add_ns = (long)(remaining % 1000) * 1000000L;
            ts.tv_sec += remaining / 1000;
            ts.tv_nsec += add_ns;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec += 1;
                ts.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&rt->cv, &rt->mtx, &ts);
        } else {
            pthread_cond_wait(&rt->cv, &rt->mtx);
        }
    }
    pthread_mutex_unlock(&rt->mtx);
    return NULL;
}

static void *search_thread_main(void *arg) {
    EngineRuntime *rt = (EngineRuntime *)arg;

    pthread_mutex_lock(&rt->mtx);
    GameState game_copy = rt->game;
    SearchLimits limits_copy = rt->limits;
    pthread_mutex_unlock(&rt->mtx);

    char bestmove[MAX_MOVE_LEN];
    search_best_move(&game_copy, &limits_copy, &rt->stop_flag, bestmove, sizeof(bestmove));

    pthread_mutex_lock(&rt->mtx);
    rt->timer_active = false;
    pthread_cond_broadcast(&rt->cv);

    if (!rt->bestmove_printed) {
        printf("bestmove %s\n", bestmove);
        rt->bestmove_printed = true;
    }
    rt->search_active = false;
    pthread_cond_broadcast(&rt->cv);
    pthread_mutex_unlock(&rt->mtx);

    return NULL;
}

static void wait_for_search_done(EngineRuntime *rt) {
    pthread_mutex_lock(&rt->mtx);
    while (rt->search_active) {
        pthread_cond_wait(&rt->cv, &rt->mtx);
    }
    rt->timer_active = false;
    pthread_cond_broadcast(&rt->cv);
    pthread_mutex_unlock(&rt->mtx);

    if (rt->has_timer_thread) {
        pthread_join(rt->timer_thread, NULL);
        rt->has_timer_thread = false;
    }
    if (rt->has_search_thread) {
        pthread_join(rt->search_thread, NULL);
        rt->has_search_thread = false;
    }
}

/* =========================================================================
 * UCI PARSING & MAIN LOOP
 * ========================================================================= */

static void parse_position(const char *line, GameState *game) {
    game->move_count = 0;
    game->start_fen[0] = '\0';

    const char *p = line + strlen("position");
    while (*p == ' ' || *p == '\t') p++;

    if (strncmp(p, "startpos", 8) == 0 && (p[8] == '\0' || p[8] == ' ')) {
        game->use_startpos = true;
        p += 8;
    } else if (strncmp(p, "fen", 3) == 0 && (p[3] == ' ' || p[3] == '\t')) {
        game->use_startpos = false;
        p += 3;
        while (*p == ' ' || *p == '\t') p++;

        const char *moves_tok = strstr(p, " moves ");
        size_t fen_len = moves_tok ? (size_t)(moves_tok - p) : strlen(p);
        if (fen_len >= sizeof(game->start_fen)) {
            fen_len = sizeof(game->start_fen) - 1;
        }
        memcpy(game->start_fen, p, fen_len);
        game->start_fen[fen_len] = '\0';
        while (fen_len > 0 && (game->start_fen[fen_len - 1] == ' ' || game->start_fen[fen_len - 1] == '\t')) {
            game->start_fen[--fen_len] = '\0';
        }
        p = moves_tok ? moves_tok : (p + strlen(p));
    }

    const char *moves_ptr = strstr(p, "moves");
    if (moves_ptr) {
        moves_ptr += strlen("moves");
        while (*moves_ptr && game->move_count < MAX_GAME_MOVES) {
            while (*moves_ptr == ' ' || *moves_ptr == '\t') moves_ptr++;
            if (!*moves_ptr) break;

            size_t i = 0;
            while (*moves_ptr && *moves_ptr != ' ' && *moves_ptr != '\t' && i + 1 < MAX_MOVE_LEN) {
                game->moves[game->move_count][i++] = *moves_ptr++;
            }
            game->moves[game->move_count][i] = '\0';
            game->move_count++;
        }
    }
}

static bool parse_node_limit(const char *value, uint64_t *nodes) {
    if (!value || !*value) return false;
    for (const char *cursor = value; *cursor; ++cursor) {
        if (!isdigit((unsigned char)*cursor)) return false;
    }

    errno = 0;
    char *end = NULL;
    unsigned long long parsed = strtoull(value, &end, 10);
    if (errno == ERANGE || end == value || *end != '\0' || parsed > UINT64_MAX) {
        return false;
    }
    *nodes = (uint64_t)parsed;
    return true;
}

static void parse_go(const char *line, SearchLimits *limits) {
    memset(limits, 0, sizeof(*limits));

    char buf[MAX_CMD_LEN];
    snprintf(buf, sizeof(buf), "%s", line);

    char *saveptr = NULL;
    char *tok = strtok_r(buf, " \t\r\n", &saveptr);
    while ((tok = strtok_r(NULL, " \t\r\n", &saveptr)) != NULL) {
        if (strcmp(tok, "depth") == 0 && (tok = strtok_r(NULL, " \t\r\n", &saveptr))) {
            limits->depth = atoi(tok);
        } else if (strcmp(tok, "movetime") == 0 && (tok = strtok_r(NULL, " \t\r\n", &saveptr))) {
            limits->movetime_ms = atoi(tok);
        } else if (strcmp(tok, "wtime") == 0 && (tok = strtok_r(NULL, " \t\r\n", &saveptr))) {
            limits->wtime_ms = atoi(tok);
        } else if (strcmp(tok, "btime") == 0 && (tok = strtok_r(NULL, " \t\r\n", &saveptr))) {
            limits->btime_ms = atoi(tok);
        } else if (strcmp(tok, "winc") == 0 && (tok = strtok_r(NULL, " \t\r\n", &saveptr))) {
            limits->winc_ms = atoi(tok);
        } else if (strcmp(tok, "binc") == 0 && (tok = strtok_r(NULL, " \t\r\n", &saveptr))) {
            limits->binc_ms = atoi(tok);
        } else if (strcmp(tok, "nodes") == 0 && (tok = strtok_r(NULL, " \t\r\n", &saveptr))) {
            uint64_t nodes;
            if (parse_node_limit(tok, &nodes)) {
                limits->nodes = nodes;
                limits->has_node_limit = true;
            }
        } else if (strcmp(tok, "infinite") == 0) {
            limits->infinite = true;
        }
    }
}

static bool parse_own_book_option(const char *command, bool *own_book) {
    const char prefix[] = "setoption name OwnBook value ";
    if (strncmp(command, prefix, sizeof(prefix) - 1) != 0) return false;

    const char *value = command + sizeof(prefix) - 1;
    while (isspace((unsigned char)*value)) value++;
    size_t value_len = strlen(value);
    while (value_len > 0 && isspace((unsigned char)value[value_len - 1])) {
        value_len--;
    }
    if (value_len == 4 && strncmp(value, "true", value_len) == 0) {
        *own_book = true;
        return true;
    }
    if (value_len == 5 && strncmp(value, "false", value_len) == 0) {
        *own_book = false;
        return true;
    }
    printf("info string invalid value for OwnBook (expected true or false)\n");
    return true;
}

static void start_search(
    EngineRuntime *rt,
    const SearchLimits *limits,
    const OpeningBook *book,
    bool own_book
) {
    wait_for_search_done(rt);

    pthread_mutex_lock(&rt->mtx);
    GameState game_copy = rt->game;
    rt->game.white_to_move = infer_white_to_move(&rt->game);
    game_copy.white_to_move = rt->game.white_to_move;
    pthread_mutex_unlock(&rt->mtx);

    char book_move[MAX_MOVE_LEN];
    if (own_book && opening_book_find_move(book, &game_copy, book_move, sizeof(book_move))) {
        printf("info string opening book\n");
        printf("bestmove %s\n", book_move);
        return;
    }
    printf("info string not in opening book\n");

    pthread_mutex_lock(&rt->mtx);
    rt->limits = *limits;
    rt->deadline_ms = compute_deadline_ms(&rt->game, &rt->limits);
    atomic_store_explicit(&rt->stop_flag, false, memory_order_release);
    rt->bestmove_printed = false;
    rt->search_active = true;
    rt->timer_active = true;
    pthread_mutex_unlock(&rt->mtx);

    if (pthread_create(&rt->timer_thread, NULL, timer_thread_main, rt) == 0) {
        rt->has_timer_thread = true;
    } else {
        pthread_mutex_lock(&rt->mtx);
        rt->timer_active = false;
        pthread_mutex_unlock(&rt->mtx);
    }

    if (pthread_create(&rt->search_thread, NULL, search_thread_main, rt) != 0) {
        pthread_mutex_lock(&rt->mtx);
        rt->search_active = false;
        rt->timer_active = false;
        pthread_cond_broadcast(&rt->cv);
        pthread_mutex_unlock(&rt->mtx);
        if (rt->has_timer_thread) {
            pthread_join(rt->timer_thread, NULL);
            rt->has_timer_thread = false;
        }
        printf("bestmove 0000\n");
    } else {
        rt->has_search_thread = true;
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stdin, NULL, _IONBF, 0);

    const char *opening_book_path;
    if (!opening_book_parse_args(argc, argv, &opening_book_path)) return EXIT_FAILURE;
    char default_book_path[MAX_CMD_LEN];
    if (!opening_book_path) {
        if (!opening_book_default_path(argv[0], default_book_path, sizeof(default_book_path))) {
            fprintf(stderr, "error: cannot resolve executable path for default opening book\n");
            return EXIT_FAILURE;
        }
        opening_book_path = default_book_path;
    }
    OpeningBook *opening_book = opening_book_load(opening_book_path);
    if (!opening_book) return EXIT_FAILURE;

    EngineRuntime rt;
    memset(&rt, 0, sizeof(rt));
    pthread_mutex_init(&rt.mtx, NULL);
    pthread_cond_init(&rt.cv, NULL);
    atomic_init(&rt.stop_flag, false);
    engine_new_game(&rt.game);
    bool own_book = true;

    char line[MAX_CMD_LEN];
    while (fgets(line, sizeof(line), stdin) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';

        char *cmd = line;
        while (*cmd == ' ' || *cmd == '\t') cmd++;
        if (*cmd == '\0') continue;

        if (strcmp(cmd, "uci") == 0) {
            printf("id name ChessC\n");
            printf("id author varkenvarken\n");
            printf("option name OwnBook type check default true\n");
            printf("uciok\n");
        } else if (strcmp(cmd, "isready") == 0) {
            printf("readyok\n");
        } else if (strncmp(cmd, "setoption", 9) == 0 &&
                   (cmd[9] == '\0' || cmd[9] == ' ' || cmd[9] == '\t')) {
            (void)parse_own_book_option(cmd, &own_book);
        } else if (strcmp(cmd, "ucinewgame") == 0) {
            wait_for_search_done(&rt);
            pthread_mutex_lock(&rt.mtx);
            engine_new_game(&rt.game);
            pthread_mutex_unlock(&rt.mtx);
        } else if (strncmp(cmd, "position", 8) == 0 && (cmd[8] == '\0' || cmd[8] == ' ' || cmd[8] == '\t')) {
            pthread_mutex_lock(&rt.mtx);
            parse_position(cmd, &rt.game);
            pthread_mutex_unlock(&rt.mtx);
        } else if (strcmp(cmd, "ascii") == 0) {
            pthread_mutex_lock(&rt.mtx);
            GameState game_copy = rt.game;
            pthread_mutex_unlock(&rt.mtx);
            print_board_ascii(&game_copy);
        } else if (strncmp(cmd, "go", 2) == 0 && (cmd[2] == '\0' || cmd[2] == ' ' || cmd[2] == '\t')) {
            SearchLimits limits;
            parse_go(cmd, &limits);
            start_search(&rt, &limits, opening_book, own_book);
        } else if (strcmp(cmd, "stop") == 0) {
            pthread_mutex_lock(&rt.mtx);
            if (rt.search_active) {
                request_stop_locked(&rt);
            }
            pthread_mutex_unlock(&rt.mtx);
        } else if (strcmp(cmd, "quit") == 0) {
            pthread_mutex_lock(&rt.mtx);
            rt.quitting = true;
            request_stop_locked(&rt);
            pthread_mutex_unlock(&rt.mtx);
            wait_for_search_done(&rt);
            break;
        }
    }

    pthread_cond_destroy(&rt.cv);
    pthread_mutex_destroy(&rt.mtx);
    opening_book_free(opening_book);
    return 0;
}
