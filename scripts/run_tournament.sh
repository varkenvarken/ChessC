#!/usr/bin/env bash
set -euo pipefail

repo_root=$(git rev-parse --show-toplevel)
cd "$repo_root"

rounds=${ROUNDS:-500}
nodes=${NODES:-1500000}
timecontrol=${TIMECONTROL:-40/10}
depth=${DEPTH:-6}
cutechess_cli=${CUTECHESS_CLI:-/cutechess/build/cutechess-cli}
stockfish=${STOCKFISH:-bin/stockfish}
reference_elo=${REFERENCE_ELO:-1550}
mode=${1:-all}
history_dir="$repo_root/history"
opening_suite="$repo_root/tournament/UHO_4060_v4.epd"
output_dir="$repo_root/tournaments"
csv_path="$output_dir/results.csv"
csv_header='timestamp,tournament_type,engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control,wins,losses,draws'

if [[ "$stockfish" != /* ]]; then
    stockfish="$repo_root/$stockfish"
fi

if [[ "$mode" != all && "$mode" != reference ]]; then
    printf 'tournament: expected mode "all" or "reference"\n' >&2
    exit 1
fi
if [[ ! "$rounds" =~ ^[1-9][0-9]*$ ]]; then
    printf 'tournament: ROUNDS must be a positive integer\n' >&2
    exit 1
fi
if [[ ! "$nodes" =~ ^[1-9][0-9]*$ ]]; then
    printf 'tournament: NODES must be a positive integer\n' >&2
    exit 1
fi
if [[ ! "$depth" =~ ^[1-9][0-9]*$ ]]; then
    printf 'tournament: DEPTH must be a positive integer\n' >&2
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
if [[ "$mode" == reference ]]; then
    if [[ ! "$reference_elo" =~ ^[0-9]{4}$ ]] ||
        (( 10#$reference_elo < 1320 || 10#$reference_elo > 3190 )); then
        printf 'tournament: REFERENCE_ELO must be between 1320 and 3190\n' >&2
        exit 1
    fi
    if [[ ! -x "$stockfish" ]]; then
        printf 'tournament: Stockfish is not executable: %s\n' "$stockfish" >&2
        exit 1
    fi
fi

mapfile -t archived_engines < <(
    find "$history_dir" -maxdepth 1 -type f -executable -name '*-uci_server' -printf '%f\n' |
        LC_ALL=C sort |
        if [[ "$mode" == reference ]]; then
            grep -E '^[0-9]{8}-[0-9]{2}:[0-9]{2}:[0-9]{2}-[[:xdigit:]]{7}-uci_server$' || true
        else
            cat
        fi
)
required_archives=2
if [[ "$mode" == reference ]]; then
    required_archives=1
fi
if (( ${#archived_engines[@]} < required_archives )); then
    if [[ "$mode" == reference ]]; then
        printf 'tournament: need an executable commit archive in %s\n' "$history_dir" >&2
    else
        printf 'tournament: need at least two executable archives in %s\n' "$history_dir" >&2
    fi
    exit 1
fi

if [[ "$mode" == reference ]]; then
    engine_a_name=${archived_engines[-1]}
    engine_b_name="stockfish-elo-$reference_elo"
    engine_b="$stockfish"
    engine_a_options=(option.OwnBook=false)
    engine_b_options=(option.UCI_LimitStrength=true "option.UCI_Elo=$reference_elo")
else
    engine_a_name=${archived_engines[-2]}
    engine_b_name=${archived_engines[-1]}
    engine_b="$history_dir/$engine_b_name"
    engine_a_options=(option.OwnBook=false)
    engine_b_options=(option.OwnBook=false)
fi
engine_a="$history_dir/$engine_a_name"
mkdir -p "$output_dir"

if [[ ! -s "$csv_path" ]]; then
    printf '%s\n' "$csv_header" > "$csv_path"
elif [[ "$(head -n 1 "$csv_path")" != "$csv_header" ]]; then
    printf 'tournament: CSV header in %s does not match the expected format\n' "$csv_path" >&2
    exit 1
fi

run_tournament() (
    local tournament_type=$1
    shift

    local run_timestamp
    local pgn_path
    local log_file
    local nodes_field=
    local depth_field=
    local time_control_field=

    case "$tournament_type" in
        nodes)
            nodes_field=$nodes
            ;;
        depth)
            depth_field=$depth
            ;;
        time_control|reference)
            time_control_field=$timecontrol
            ;;
        *)
            printf 'tournament: unknown tournament type: %s\n' "$tournament_type" >&2
            exit 1
            ;;
    esac

    run_timestamp=$(date '+%Y%m%d-%H:%M:%S')
    pgn_path="$output_dir/$run_timestamp-$tournament_type-$engine_a_name-vs-$engine_b_name.pgn"
    if [[ -e "$pgn_path" ]]; then
        printf 'tournament: result file already exists: %s\n' "$pgn_path" >&2
        exit 1
    fi

    # terminate if down by more than a rook and a pawn for at least 3 moves or nothing changes by more than 10 centipawns for 8 moves
    log_file=$(mktemp)
    trap 'rm -f -- "$log_file"' EXIT
    if ! "$cutechess_cli" \
        -engine "name=$engine_a_name" "cmd=$engine_a" proto=uci "${engine_a_options[@]}" \
        -engine "name=$engine_b_name" "cmd=$engine_b" proto=uci "${engine_b_options[@]}" \
        -each "$@" \
        -openings "file=$opening_suite" format=epd order=random plies=20 \
        -games 2 -rounds "$rounds" -repeat \
        -resign movecount=3 score=600 twosided=true \
        -draw movenumber=40 movecount=8 score=10 \
        -srand 2 -concurrency 12 \
        -pgnout "$pgn_path" 2>&1 | tee "$log_file"; then
        printf 'tournament: Cutechess failed; see output above\n' >&2
        exit 1
    fi

    local metrics
    metrics=$(awk -v first="$engine_a_name" -v second="$engine_b_name" '
        $1 == "Score" && $2 == "of" && $3 == first && $4 == "vs" && $5 == second ":" {
            wins = $6
            losses = $8
            draws = $10
            found_score = 1
        }
        $1 == "Elo" && $2 == "difference:" {
            relative_elo = $3
            elo_error = $5
            sub(/,$/, "", elo_error)
            found_elo = 1
        }
        END {
            if (!found_score || !found_elo) exit 1
            print relative_elo, elo_error, wins, losses, draws
        }
    ' "$log_file") || {
        printf 'tournament: could not find final results in Cutechess output\n' >&2
        exit 1
    }
    local relative_elo elo_error wins losses draws
    read -r relative_elo elo_error wins losses draws <<< "$metrics"

    printf '"%s","%s","%s","%s",%s,%s,%s,%s,"%s",%s,%s,%s\n' \
        "$run_timestamp" "$tournament_type" "$engine_a_name" "$engine_b_name" \
        "$relative_elo" "$elo_error" "$nodes_field" "$depth_field" \
        "$time_control_field" "$wins" "$losses" "$draws" >> "$csv_path"
    printf 'Saved %s PGN: %s\n' "$tournament_type" "$pgn_path"
)

if [[ "$mode" == reference ]]; then
    run_tournament reference "tc=$timecontrol"
else
    run_tournament nodes tc=inf "nodes=$nodes"
    run_tournament depth tc=inf "depth=$depth"
    run_tournament time_control "tc=$timecontrol"
fi
