#!/usr/bin/env python3
import json
import sys
from pathlib import Path


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: update_coverage_badge.py SUMMARY_JSON OUTPUT_SVG")

    summary = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    if summary["line_total"] == 0:
        raise SystemExit("coverage summary contains no source lines")

    percent = float(summary["line_percent"])
    label = f"{percent:.1f}%"
    color = (
        "#4c1"
        if percent >= 80
        else "#97ca00"
        if percent >= 60
        else "#dfb317"
        if percent >= 40
        else "#e05d44"
    )
    svg = f"""<svg xmlns="http://www.w3.org/2000/svg" width="122" height="20" role="img" aria-label="coverage: {label}">
  <linearGradient id="b" x2="0" y2="100%">
    <stop offset="0" stop-color="#bbb" stop-opacity=".1"/>
    <stop offset="1" stop-opacity=".1"/>
  </linearGradient>
  <clipPath id="a"><rect width="122" height="20" rx="3"/></clipPath>
  <g clip-path="url(#a)">
    <path fill="#555" d="M0 0h66v20H0z"/>
    <path fill="{color}" d="M66 0h56v20H66z"/>
    <path fill="url(#b)" d="M0 0h122v20H0z"/>
  </g>
  <g fill="#fff" text-anchor="middle" font-family="Verdana,Geneva,sans-serif" font-size="11">
    <text x="33" y="14">coverage</text>
    <text x="94" y="14">{label}</text>
  </g>
</svg>
"""
    Path(sys.argv[2]).write_text(svg, encoding="utf-8")


if __name__ == "__main__":
    main()
