#include "negamax.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_POSITION_LINE 512
#define MAX_POSITIONS 256

typedef struct {
    char phase[32];
    char fen[256];
} BenchmarkPosition;

typedef struct {
    uint64_t nodes;
    uint64_t elapsed_ns;
    unsigned int count;
} PhaseTotals;

static int is_blank_or_comment(const char *line) {
    while (isspace((unsigned char)*line)) line++;
    return *line == '\0' || *line == '#';
}

static int read_positions(const char *path, BenchmarkPosition *positions, size_t capacity,
                          size_t *count) {
    FILE *file = fopen(path, "r");
    if (!file) {
        fprintf(stderr, "benchmark: cannot open '%s': %s\n", path, strerror(errno));
        return -1;
    }

    char line[MAX_POSITION_LINE];
    size_t lineno = 0;
    *count = 0;
    while (fgets(line, sizeof(line), file)) {
        lineno++;
        if (is_blank_or_comment(line)) continue;
        line[strcspn(line, "\r\n")] = '\0';
        char *position = line;
        char *separator = strchr(position, '|');
        if (!separator) {
            fprintf(stderr, "benchmark: %s:%zu: expected phase|FEN\n", path, lineno);
            fclose(file);
            return -1;
        }
        *separator++ = '\0';
        while (isspace((unsigned char)*position)) position++;
        char *phase_end = line + strlen(line);
        while (phase_end > line && isspace((unsigned char)phase_end[-1])) *--phase_end = '\0';
        while (isspace((unsigned char)*separator)) separator++;
        char *fen_end = separator + strlen(separator);
        while (fen_end > separator && isspace((unsigned char)fen_end[-1])) *--fen_end = '\0';
        if (*line == '\0' || *separator == '\0') {
            fprintf(stderr, "benchmark: %s:%zu: phase and FEN must be non-empty\n", path, lineno);
            fclose(file);
            return -1;
        }
        if (*count == capacity) {
            fprintf(stderr, "benchmark: too many positions (limit %zu)\n", capacity);
            fclose(file);
            return -1;
        }
        if (strlen(line) >= sizeof(positions[*count].phase) ||
            strlen(separator) >= sizeof(positions[*count].fen)) {
            fprintf(stderr, "benchmark: %s:%zu: phase or FEN is too long\n", path, lineno);
            fclose(file);
            return -1;
        }
        snprintf(positions[*count].phase, sizeof(positions[*count].phase), "%s", line);
        snprintf(positions[*count].fen, sizeof(positions[*count].fen), "%s", separator);
        (*count)++;
    }

    if (ferror(file)) {
        fprintf(stderr, "benchmark: error reading '%s'\n", path);
        fclose(file);
        return -1;
    }
    fclose(file);
    if (*count == 0) {
        fprintf(stderr, "benchmark: no positions found in '%s'\n", path);
        return -1;
    }
    return 0;
}

static double nps_for(uint64_t nodes, uint64_t elapsed_ns) {
    return elapsed_ns == 0 ? 0.0 : (double)nodes * 1000000000.0 / (double)elapsed_ns;
}

static void usage(const char *program) {
    fprintf(stderr, "Usage: %s [depth [positions-file]]\n", program);
    fprintf(stderr, "Defaults: depth 5, benchmark.positions\n");
}

int main(int argc, char **argv) {
    int depth = 5;
    const char *positions_path = "benchmark.positions";
    if (argc > 3) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }
    if (argc >= 2) {
        char *end = NULL;
        errno = 0;
        long parsed = strtol(argv[1], &end, 10);
        if (errno || end == argv[1] || *end != '\0' || parsed < 1 || parsed > 64) {
            fprintf(stderr, "benchmark: depth must be an integer from 1 to 64\n");
            return EXIT_FAILURE;
        }
        depth = (int)parsed;
    }
    if (argc == 3) positions_path = argv[2];

    BenchmarkPosition positions[MAX_POSITIONS];
    size_t count = 0;
    if (read_positions(positions_path, positions, MAX_POSITIONS, &count) != 0) {
        return EXIT_FAILURE;
    }

    PhaseTotals totals[MAX_POSITIONS] = {{0}};
    char phase_names[MAX_POSITIONS][32];
    size_t phase_count = 0;
    uint64_t overall_nodes = 0, overall_ns = 0;

    printf("Fixed-depth chess search benchmark (depth %d)\n", depth);
    printf("%-12s %-4s %-10s %-12s %-12s %s\n", "phase", "#", "nodes", "time (ms)", "NPS", "bestmove");

    for (size_t i = 0; i < count; ++i) {
        size_t phase_index = 0;
        while (phase_index < phase_count && strcmp(phase_names[phase_index], positions[i].phase) != 0)
            phase_index++;
        if (phase_index == phase_count) {
            size_t phase_length = strlen(positions[i].phase);
            memcpy(phase_names[phase_count], positions[i].phase, phase_length + 1);
            phase_count++;
        }

        GameState game = {0};
        game.use_startpos = false;
        snprintf(game.start_fen, sizeof(game.start_fen), "%s", positions[i].fen);
        SearchLimits limits = {.depth = depth};
        char bestmove[MAX_MOVE_LEN];
        uint64_t nodes = 0, elapsed_ns = 0;
        search_best_move_with_metrics(&game, &limits, NULL, bestmove, sizeof(bestmove),
                                      &nodes, &elapsed_ns, false);

        totals[phase_index].nodes += nodes;
        totals[phase_index].elapsed_ns += elapsed_ns;
        totals[phase_index].count++;
        overall_nodes += nodes;
        overall_ns += elapsed_ns;
        printf("%-12s %-4zu %-10llu %-12.3f %-12.0f %s\n",
               positions[i].phase, i + 1, (unsigned long long)nodes,
               (double)elapsed_ns / 1000000.0, nps_for(nodes, elapsed_ns), bestmove);
    }

    puts("\nAverage throughput (total nodes / total elapsed time):");
    for (size_t i = 0; i < phase_count; ++i) {
        printf("%-12s positions=%u nodes=%llu time=%.3f ms average_nps=%.0f\n",
               phase_names[i], totals[i].count, (unsigned long long)totals[i].nodes,
               (double)totals[i].elapsed_ns / 1000000.0,
               nps_for(totals[i].nodes, totals[i].elapsed_ns));
    }
    printf("%-12s positions=%zu nodes=%llu time=%.3f ms average_nps=%.0f\n",
           "overall", count, (unsigned long long)overall_nodes,
           (double)overall_ns / 1000000.0, nps_for(overall_nodes, overall_ns));
    return EXIT_SUCCESS;
}
