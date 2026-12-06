#include "negamax.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

typedef struct {
    uint64_t nodes;
    uint64_t elapsed_ns;
    char bestmove[MAX_MOVE_LEN];
} PositionResult;

static double nps_for(uint64_t nodes, uint64_t elapsed_ns);

static int is_blank_or_comment(const char *line) {
    while (isspace((unsigned char)*line)) line++;
    return *line == '\0' || *line == '#';
}

static int get_commit_hash(char *hash, size_t size) {
    FILE *git = popen("git rev-parse HEAD", "r");
    if (!git) {
        fprintf(stderr, "benchmark: cannot determine the current commit: %s\n",
                strerror(errno));
        return -1;
    }

    char full_hash[128];
    int read_ok = fgets(full_hash, sizeof(full_hash), git) != NULL;
    int status = pclose(git);
    if (!read_ok || status != 0) {
        fprintf(stderr, "benchmark: cannot determine the current commit\n");
        return -1;
    }
    full_hash[strcspn(full_hash, "\r\n")] = '\0';
    if (strlen(full_hash) < 7 || size < 8) {
        fprintf(stderr, "benchmark: invalid commit hash\n");
        return -1;
    }
    for (size_t i = 0; i < 7; ++i) {
        if (!isxdigit((unsigned char)full_hash[i])) {
            fprintf(stderr, "benchmark: invalid commit hash\n");
            return -1;
        }
    }
    memcpy(hash, full_hash, 7);
    hash[7] = '\0';
    return 0;
}

static int write_report(FILE *output, int depth, const BenchmarkPosition *positions,
                        const PositionResult *results, size_t count,
                        char phase_names[][32], const PhaseTotals *totals,
                        size_t phase_count, uint64_t overall_nodes, uint64_t overall_ns) {
    if (fprintf(output, "Fixed-depth chess search benchmark (depth %d)\n", depth) < 0 ||
        fprintf(output, "%-12s %-4s %-10s %-12s %-12s %s\n",
                "phase", "#", "nodes", "time (ms)", "NPS", "bestmove") < 0) {
        return -1;
    }

    for (size_t i = 0; i < count; ++i) {
        if (fprintf(output, "%-12s %-4zu %-10llu %-12.3f %-12.0f %s\n",
                    positions[i].phase, i + 1,
                    (unsigned long long)results[i].nodes,
                    (double)results[i].elapsed_ns / 1000000.0,
                    nps_for(results[i].nodes, results[i].elapsed_ns),
                    results[i].bestmove) < 0) {
            return -1;
        }
    }

    if (fprintf(output, "\nAverage throughput (total nodes / total elapsed time):\n") < 0) {
        return -1;
    }
    for (size_t i = 0; i < phase_count; ++i) {
        if (fprintf(output, "%-12s positions=%u nodes=%llu time=%.3f ms average_nps=%.0f\n",
                    phase_names[i], totals[i].count,
                    (unsigned long long)totals[i].nodes,
                    (double)totals[i].elapsed_ns / 1000000.0,
                    nps_for(totals[i].nodes, totals[i].elapsed_ns)) < 0) {
            return -1;
        }
    }
    return fprintf(output, "%-12s positions=%zu nodes=%llu time=%.3f ms average_nps=%.0f\n",
                   "overall", count, (unsigned long long)overall_nodes,
                   (double)overall_ns / 1000000.0,
                   nps_for(overall_nodes, overall_ns)) < 0 ? -1 : 0;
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
    const char *positions_path = "benchmarks/benchmark.positions";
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

    char commit[8];
    if (get_commit_hash(commit, sizeof(commit)) != 0) {
        return EXIT_FAILURE;
    }
    time_t now = time(NULL);
    struct tm local_time;
    char timestamp[32];
    if (now == (time_t)-1 || localtime_r(&now, &local_time) == NULL ||
        strftime(timestamp, sizeof(timestamp), "%Y%m%d-%H:%M:%S", &local_time) == 0) {
        fprintf(stderr, "benchmark: cannot determine the current time\n");
        return EXIT_FAILURE;
    }

    PhaseTotals totals[MAX_POSITIONS] = {{0}};
    PositionResult results[MAX_POSITIONS] = {{0}};
    char phase_names[MAX_POSITIONS][32];
    size_t phase_count = 0;
    uint64_t overall_nodes = 0, overall_ns = 0;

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
        PositionResult *result = &results[i];
        search_best_move_with_metrics(&game, &limits, NULL, result->bestmove,
                                      sizeof(result->bestmove), &result->nodes,
                                      &result->elapsed_ns, false);

        totals[phase_index].nodes += result->nodes;
        totals[phase_index].elapsed_ns += result->elapsed_ns;
        totals[phase_index].count++;
        overall_nodes += result->nodes;
        overall_ns += result->elapsed_ns;
    }

    char report_path[256];
    int path_length = snprintf(report_path, sizeof(report_path),
                               "benchmarks/%s-%s-%.4e.benchmark",
                               timestamp, commit, nps_for(overall_nodes, overall_ns));
    if (path_length < 0 || (size_t)path_length >= sizeof(report_path)) {
        fprintf(stderr, "benchmark: generated report filename is too long\n");
        return EXIT_FAILURE;
    }

    int stdout_error = write_report(stdout, depth, positions, results, count,
                                    phase_names, totals, phase_count,
                                    overall_nodes, overall_ns);
    if (fflush(stdout) != 0) stdout_error = -1;
    if (stdout_error != 0) {
        fprintf(stderr, "benchmark: error writing report to stdout\n");
    }

    FILE *report = fopen(report_path, "wx");
    if (!report) {
        fprintf(stderr, "benchmark: cannot create '%s': %s\n",
                report_path, strerror(errno));
        return EXIT_FAILURE;
    }
    int report_error = write_report(report, depth, positions, results, count,
                                    phase_names, totals, phase_count,
                                    overall_nodes, overall_ns);
    if (fclose(report) != 0) report_error = -1;
    if (report_error != 0) {
        fprintf(stderr, "benchmark: error writing '%s'\n", report_path);
        return EXIT_FAILURE;
    }
    if (stdout_error != 0) return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
