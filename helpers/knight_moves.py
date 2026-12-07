KNIGHT_OFFSETS = [
    (-2, -1), (-2, 1),
    (-1, -2), (-1, 2),
    ( 1, -2), ( 1, 2),
    ( 2, -1), ( 2, 1),
]


def generate_c_knight_tables(
    moves_name: str = "knight_moves",
    counts_name: str = "knight_move_counts",
) -> str:
    move_rows: list[str] = []
    counts: list[str] = []

    for sq in range(64):
        file = sq % 8
        rank = sq // 8
        targets: list[int] = []

        for df, dr in KNIGHT_OFFSETS:
            nf = file + df
            nr = rank + dr
            if 0 <= nf < 8 and 0 <= nr < 8:
                targets.append(nr * 8 + nf)

        sq_name = f"{chr(ord('a') + file)}{rank + 1}"
        counts.append(f"{len(targets):2d}")
        padded = targets + [0] * (8 - len(targets))
        move_rows.append(f"    {{ {', '.join(f'{t:2d}' for t in padded)} }}, // {sq:2d} ({sq_name}): {len(targets)}")

    moves_decl = f"const int {moves_name}[64][8] = {{\n" + "\n".join(move_rows) + "\n};\n"
    counts_decl = f"const int {counts_name}[64] = {{\n    " + ", ".join(counts) + "\n};\n"
    return moves_decl + "\n" + counts_decl + "\n#define MAX_KNIGHT_MOVES 8\n"


if __name__ == "__main__":
    print(generate_c_knight_tables())
