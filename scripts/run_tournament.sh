#!/usr/bin/env bash
set -euo pipefail

repo_root=$(git rev-parse --show-toplevel)
cd "$repo_root"

rounds=${ROUNDS:-500}
nodes=${NODES:-5000000}
timecontrol=${TIMECONTROL:-40/10}
depth=${DEPTH:-5}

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


# running node limited test
log_file=$(mktemp)
csv_migration_file=
cleanup() {
    rm -f -- "$log_file"
    if [[ -n "$csv_migration_file" ]]; then
        rm -f -- "$csv_migration_file"
    fi
}
trap cleanup EXIT
if ! "$cutechess_cli" \
    -engine "name=$engine_a_name" "cmd=$engine_a" proto=uci \
    -engine "name=$engine_b_name" "cmd=$engine_b" proto=uci \
    -each option.OwnBook=false tc=inf nodes="$nodes"\
    -openings "file=$opening_suite" format=epd order=random plies=20 \
    -games 2 \
    -rounds "$rounds" -repeat -concurrency 16 \
    -pgnout "$pgn_path" 2>&1 | tee "$log_file"; then
    printf 'tournament: Cutechess failed; see output above\n' >&2
    exit 1
fi

elo_metrics=$(awk '
    $1 == "Elo" && $2 == "difference:" {
        relative_elo = $3
        elo_error = $5
        sub(/,$/, "", elo_error)
        found = 1
    }
    END {
        if (!found) exit 1
        print relative_elo, elo_error
    }
' "$log_file") || {
    printf 'tournament: could not find the Elo difference in Cutechess output\n' >&2
    exit 1
}
read -r relative_elo elo_error <<< "$elo_metrics"

if [[ ! -s "$csv_path" ]]; then
    printf 'engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control\n' > "$csv_path"
else
    csv_header=$(head -n 1 "$csv_path")
    case "$csv_header" in
        engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control)
            ;;
        engine_a,engine_b,relative_elo,elo_error)
            ;;
        engine_a,engine_b,relative_elo)
            csv_migration_file=$(mktemp "${csv_path}.XXXXXX")
            awk 'NR == 1 { print $0 ",elo_error"; next } { print $0 "," }' \
                "$csv_path" > "$csv_migration_file"
            chmod --reference="$csv_path" "$csv_migration_file"
            mv -- "$csv_migration_file" "$csv_path"
            csv_migration_file=
            ;;
        *)
            printf 'tournament: unsupported CSV header in %s\n' "$csv_path" >&2
            exit 1
            ;;
    esac
fi
printf '"%s","%s",%s,%s,%s,,\n' "$engine_a_name" "$engine_b_name"\
    "$relative_elo" "$elo_error" "$nodes">> "$csv_path"
printf 'Saved tournament PGN: %s\nAppended Cutechess Elo and error to: %s\n' \
    "$pgn_path" "$csv_path"

# running depth limited test
log_file=$(mktemp)
csv_migration_file=
cleanup() {
    rm -f -- "$log_file"
    if [[ -n "$csv_migration_file" ]]; then
        rm -f -- "$csv_migration_file"
    fi
}
trap cleanup EXIT
if ! "$cutechess_cli" \
    -engine "name=$engine_a_name" "cmd=$engine_a" proto=uci \
    -engine "name=$engine_b_name" "cmd=$engine_b" proto=uci \
    -each option.OwnBook=false tc=inf depth="$depth"\
    -openings "file=$opening_suite" format=epd order=random plies=20 \
    -games 2 \
    -rounds "$rounds" -repeat -concurrency 16 \
    -pgnout "$pgn_path" 2>&1 | tee "$log_file"; then
    printf 'tournament: Cutechess failed; see output above\n' >&2
    exit 1
fi

elo_metrics=$(awk '
    $1 == "Elo" && $2 == "difference:" {
        relative_elo = $3
        elo_error = $5
        sub(/,$/, "", elo_error)
        found = 1
    }
    END {
        if (!found) exit 1
        print relative_elo, elo_error
    }
' "$log_file") || {
    printf 'tournament: could not find the Elo difference in Cutechess output\n' >&2
    exit 1
}
read -r relative_elo elo_error <<< "$elo_metrics"

if [[ ! -s "$csv_path" ]]; then
    printf 'engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control\n' > "$csv_path"
else
    csv_header=$(head -n 1 "$csv_path")
    case "$csv_header" in
        engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control)
            ;;
        engine_a,engine_b,relative_elo,elo_error)
            ;;
        engine_a,engine_b,relative_elo)
            csv_migration_file=$(mktemp "${csv_path}.XXXXXX")
            awk 'NR == 1 { print $0 ",elo_error"; next } { print $0 "," }' \
                "$csv_path" > "$csv_migration_file"
            chmod --reference="$csv_path" "$csv_migration_file"
            mv -- "$csv_migration_file" "$csv_path"
            csv_migration_file=
            ;;
        *)
            printf 'tournament: unsupported CSV header in %s\n' "$csv_path" >&2
            exit 1
            ;;
    esac
fi
printf '"%s","%s",%s,%s,,%s,\n' "$engine_a_name" "$engine_b_name"\
    "$relative_elo" "$elo_error" "$depth">> "$csv_path"
printf 'Saved tournament PGN: %s\nAppended Cutechess Elo and error to: %s\n' \
    "$pgn_path" "$csv_path"

# running time limited test
log_file=$(mktemp)
csv_migration_file=
cleanup() {
    rm -f -- "$log_file"
    if [[ -n "$csv_migration_file" ]]; then
        rm -f -- "$csv_migration_file"
    fi
}
trap cleanup EXIT
if ! "$cutechess_cli" \
    -engine "name=$engine_a_name" "cmd=$engine_a" proto=uci \
    -engine "name=$engine_b_name" "cmd=$engine_b" proto=uci \
    -each option.OwnBook=false tc=inf tc="$timecontrol"\
    -openings "file=$opening_suite" format=epd order=random plies=20 \
    -games 2 \
    -rounds "$rounds" -repeat -concurrency 16 \
    -pgnout "$pgn_path" 2>&1 | tee "$log_file"; then
    printf 'tournament: Cutechess failed; see output above\n' >&2
    exit 1
fi

elo_metrics=$(awk '
    $1 == "Elo" && $2 == "difference:" {
        relative_elo = $3
        elo_error = $5
        sub(/,$/, "", elo_error)
        found = 1
    }
    END {
        if (!found) exit 1
        print relative_elo, elo_error
    }
' "$log_file") || {
    printf 'tournament: could not find the Elo difference in Cutechess output\n' >&2
    exit 1
}
read -r relative_elo elo_error <<< "$elo_metrics"

if [[ ! -s "$csv_path" ]]; then
    printf 'engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control\n' > "$csv_path"
else
    csv_header=$(head -n 1 "$csv_path")
    case "$csv_header" in
        engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control)
            ;;
        engine_a,engine_b,relative_elo,elo_error)
            ;;
        engine_a,engine_b,relative_elo)
            csv_migration_file=$(mktemp "${csv_path}.XXXXXX")
            awk 'NR == 1 { print $0 ",elo_error"; next } { print $0 "," }' \
                "$csv_path" > "$csv_migration_file"
            chmod --reference="$csv_path" "$csv_migration_file"
            mv -- "$csv_migration_file" "$csv_path"
            csv_migration_file=
            ;;
        *)
            printf 'tournament: unsupported CSV header in %s\n' "$csv_path" >&2
            exit 1
            ;;
    esac
fi
printf '"%s","%s",%s,%s,,,"%s"\n' "$engine_a_name" "$engine_b_name"\
    "$relative_elo" "$elo_error" "$timecontrol">> "$csv_path"
printf 'Saved tournament PGN: %s\nAppended Cutechess Elo and error to: %s\n' \
    "$pgn_path" "$csv_path"
