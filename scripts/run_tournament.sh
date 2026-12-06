#!/usr/bin/env bash
set -euo pipefail

repo_root=$(git rev-parse --show-toplevel)
cd "$repo_root"

rounds=${ROUNDS:-500}
cutechess_cli=${CUTECHESS_CLI:-/cutechess/build/cutechess-cli}
history_dir="$repo_root/history"
opening_suite="$repo_root/tournament/UHO_4060_v4.epd"
output_dir="$repo_root/tournaments"

if [[ ! "$rounds" =~ ^[1-9][0-9]*$ ]]; then
    printf 'tournament: ROUNDS must be a positive integer\n' >&2
    exit 1
fi
if [[ ! -x "$cutechess_cli" ]]; then
    printf 'tournament: Cutechess CLI is not executable: %s\n' "$cutechess_cli" >&2
    exit 1
fi
if [[ ! -f "$opening_suite" ]]; then
    printf 'tournament: opening suite not found: %s\n' "$opening_suite" >&2
    exit 1
fi

mapfile -t archived_engines < <(
    find "$history_dir" -maxdepth 1 -type f -executable -name '*-uci_server' -printf '%f\n' |
        LC_ALL=C sort
)
if (( ${#archived_engines[@]} < 2 )); then
    printf 'tournament: need at least two executable archives in %s\n' "$history_dir" >&2
    exit 1
fi

engine_a_name=${archived_engines[-2]}
engine_b_name=${archived_engines[-1]}
engine_a="$history_dir/$engine_a_name"
engine_b="$history_dir/$engine_b_name"
timestamp=$(date '+%Y%m%d-%H:%M:%S')
mkdir -p "$output_dir"

pgn_path="$output_dir/$timestamp-$engine_a_name-vs-$engine_b_name.pgn"
csv_path="$output_dir/results.csv"
if [[ -e "$pgn_path" ]]; then
    printf 'tournament: result file already exists: %s\n' "$pgn_path" >&2
    exit 1
fi

log_file=$(mktemp)
trap 'rm -f -- "$log_file"' EXIT
if ! "$cutechess_cli" \
    -engine "name=$engine_a_name" "cmd=$engine_a" proto=uci \
    -engine "name=$engine_b_name" "cmd=$engine_b" proto=uci \
    -each option.OwnBook=false tc=40/10 \
    -openings "file=$opening_suite" format=epd order=random plies=20 \
    -rounds "$rounds" -repeat -concurrency 16 \
    -pgnout "$pgn_path" 2>&1 | tee "$log_file"; then
    printf 'tournament: Cutechess failed; see output above\n' >&2
    exit 1
fi

score=$(awk -v first="$engine_a_name" -v second="$engine_b_name" '
    $1 == "Score" && $2 == "of" && $3 == first && $4 == "vs" && $5 == second ":" {
        wins = $6
        losses = $8
        draws = $10
        found = 1
    }
    END {
        if (!found) exit 1
        print wins, losses, draws
    }
' "$log_file") || {
    printf 'tournament: could not find the final score in Cutechess output\n' >&2
    exit 1
}
read -r wins losses draws <<< "$score"
relative_elo=$(awk -v wins="$wins" -v losses="$losses" -v draws="$draws" '
    BEGIN {
        total = wins + losses + draws
        if (total == 0) exit 1
        score_a = wins + draws / 2 + 0.5
        score_b = losses + draws / 2 + 0.5
        printf "%+.1f", 400 * log(score_a / score_b) / log(10)
    }
') || {
    printf 'tournament: cannot calculate relative strength from the final score\n' >&2
    exit 1
}

if [[ ! -s "$csv_path" ]]; then
    printf 'engine_a,engine_b,relative_elo\n' > "$csv_path"
fi
printf '"%s","%s",%s\n' "$engine_a_name" "$engine_b_name" "$relative_elo" >> "$csv_path"
printf 'Saved tournament PGN: %s\nAppended relative Elo to: %s\n' "$pgn_path" "$csv_path"
