BISHOP_DIRS = [(-1, -1), (-1, 1), (1, -1), (1, 1)]


def generate_c_bishop_ray_masks() -> str:
    ray_mask_rows: list[str] = []

    for sq in range(64):
        file = sq % 8
        rank = sq // 8
        ray_masks: list[str] = []

        for df, dr in BISHOP_DIRS:
            nf, nr = file + df, rank + dr
            ray_mask = 0
            while 0 <= nf < 8 and 0 <= nr < 8:
                target = nr * 8 + nf
                ray_mask |= 1 << target
                nf += df
                nr += dr
            ray_masks.append(f"UINT64_C(0x{ray_mask:016X})")
        ray_masks.extend(
            ["UINT64_C(0x0000000000000000)"] * (8 - len(ray_masks))
        )

        sq_name = f"{chr(ord('a') + file)}{rank + 1}"
        ray_mask_rows.append(f"    {{ {', '.join(ray_masks)} }}, // {sq:2d} ({sq_name})")

    return (
        "const uint64_t bishop_ray_masks[64][8] = {\n"
        + "\n".join(ray_mask_rows)
        + "\n};\n"
    )


if __name__ == "__main__":
    print(generate_c_bishop_ray_masks())