#define main uci_server_program_main
#include "../src/uci_server.c"
#undef main

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* The UCI parser tests do not start a search worker. */
void search_best_move(const GameState *game, const SearchLimits *limits,
                      const atomic_bool *stop_flag, char *out_bestmove,
                      size_t out_size) {
    (void)game;
    (void)limits;
    (void)stop_flag;
    snprintf(out_bestmove, out_size, "e2e4");
}

void print_board_ascii(const GameState *game) {
    (void)game;
}

static void test_new_game_and_position_parsing(void) {
    GameState game;
    memset(&game, 0x7f, sizeof(game));
    engine_new_game(&game);
    assert(game.use_startpos && game.white_to_move && game.move_count == 0);
    assert(game.start_fen[0] == '\0');

    parse_position("position startpos moves e2e4 e7e5", &game);
    assert(game.use_startpos && game.move_count == 2);
    assert(strcmp(game.moves[0], "e2e4") == 0);
    assert(strcmp(game.moves[1], "e7e5") == 0);

    parse_position("position fen 8/8/8/8/8/8/8/K6k b - - 0 1 moves h1g1", &game);
    assert(!game.use_startpos);
    assert(strcmp(game.start_fen, "8/8/8/8/8/8/8/K6k b - - 0 1") == 0);
    assert(game.move_count == 1 && strcmp(game.moves[0], "h1g1") == 0);
}

static void test_go_parsing(void) {
    SearchLimits limits;
    parse_go("go depth 7 movetime 1200 wtime 5000 btime 4000 winc 100 binc 200 nodes 250000", &limits);
    assert(limits.depth == 7 && limits.movetime_ms == 1200);
    assert(limits.wtime_ms == 5000 && limits.btime_ms == 4000);
    assert(limits.winc_ms == 100 && limits.binc_ms == 200);
    assert(limits.has_node_limit && limits.nodes == 250000);
    assert(!limits.infinite);
    parse_go("go infinite", &limits);
    assert(limits.infinite && limits.depth == 0 && limits.movetime_ms == 0);
    assert(!limits.has_node_limit);
    parse_go("go nodes 0", &limits);
    assert(limits.has_node_limit && limits.nodes == 0);
    parse_go("go nodes -1", &limits);
    assert(!limits.has_node_limit);
}

static void test_opening_book(void) {
    OpeningBook *book = opening_book_load("src/opening_book.txt");
    assert(book != NULL);

    GameState game = {0};
    game.use_startpos = true;
    char move[MAX_MOVE_LEN];
    assert(opening_book_find_move(book, &game, move, sizeof(move)));
    assert(strcmp(move, "e2e4") == 0);

    parse_position("position startpos moves e2e4 e7e5", &game);
    assert(opening_book_find_move(book, &game, move, sizeof(move)));
    assert(strcmp(move, "g1f3") == 0);

    parse_position("position startpos moves e2e4 d2d4", &game);
    assert(!opening_book_find_move(book, &game, move, sizeof(move)));
    parse_position("position fen 8/8/8/8/8/8/8/K6k w - - 0 1", &game);
    assert(!opening_book_find_move(book, &game, move, sizeof(move)));
    opening_book_free(book);
}

static void test_own_book_option_and_cli(void) {
    bool own_book = true;
    assert(parse_own_book_option("setoption name OwnBook value false", &own_book));
    assert(!own_book);
    assert(parse_own_book_option("setoption name OwnBook value true", &own_book));
    assert(own_book);
    assert(!parse_own_book_option("setoption name OtherOption value true", &own_book));

    const char *path = NULL;
    char *args[] = {"uci_server", "--openingbook", "custom.txt"};
    assert(opening_book_parse_args(3, args, &path));
    assert(strcmp(path, "custom.txt") == 0);
    char *equals_args[] = {"uci_server", "--openingbook=other.txt"};
    assert(opening_book_parse_args(2, equals_args, &path));
    assert(strcmp(path, "other.txt") == 0);

    char *default_args[] = {"/tmp/bin/uci_server"};
    assert(opening_book_parse_args(1, default_args, &path));
    assert(path == NULL);
    char default_path[MAX_CMD_LEN];
    assert(opening_book_default_path(default_args[0], default_path, sizeof(default_path)));
    assert(strcmp(default_path, "/tmp/bin/opening_book.txt") == 0);
}

static void test_side_inference_and_deadlines(void) {
    GameState game = {0};
    game.use_startpos = true;
    assert(infer_white_to_move(&game));
    game.move_count = 1;
    assert(!infer_white_to_move(&game));

    game.use_startpos = false;
    snprintf(game.start_fen, sizeof(game.start_fen), "8/8/8/8/8/8/8/K6k b - - 0 1");
    game.move_count = 0;
    assert(!infer_white_to_move(&game));
    game.move_count = 1;
    assert(infer_white_to_move(&game));

    SearchLimits limits = {.infinite = true};
    assert(compute_deadline_ms(&game, &limits) == 0);
    limits = (SearchLimits){.movetime_ms = 3};
    int before = now_monotonic_ms();
    int deadline = compute_deadline_ms(&game, &limits);
    assert(deadline >= before + 2 && deadline <= before + 4);
    limits = (SearchLimits){.movetime_ms = 100};
    before = now_monotonic_ms();
    deadline = compute_deadline_ms(&game, &limits);
    assert(deadline >= before + 94 && deadline <= before + 96);
    limits = (SearchLimits){.wtime_ms = 1000};
    game.white_to_move = true;
    before = now_monotonic_ms();
    deadline = compute_deadline_ms(&game, &limits);
    assert(deadline >= before + 39 && deadline <= before + 41);
    limits = (SearchLimits){0};
    assert(compute_deadline_ms(&game, &limits) == 0);
}

static void test_stop_request(void) {
    EngineRuntime rt;
    memset(&rt, 0, sizeof(rt));
    assert(pthread_mutex_init(&rt.mtx, NULL) == 0);
    assert(pthread_cond_init(&rt.cv, NULL) == 0);
    atomic_init(&rt.stop_flag, false);
    request_stop_locked(&rt);
    assert(atomic_load_explicit(&rt.stop_flag, memory_order_acquire));
    pthread_cond_destroy(&rt.cv);
    pthread_mutex_destroy(&rt.mtx);
}

int main(void) {
    test_new_game_and_position_parsing();
    test_go_parsing();
    test_opening_book();
    test_own_book_option_and_cli();
    test_side_inference_and_deadlines();
    test_stop_request();
    puts("uci_server tests: ok");
    return 0;
}
