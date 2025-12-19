#!/usr/bin/env python3
import re
import sys
from pathlib import Path


def parse_scores(path: Path) -> dict[int, int]:
    scores: dict[int, int] = {}
    line_re = re.compile(r"#(\d+)\s+.*Accepted(\d+)")
    for line in path.read_text().splitlines():
        m = line_re.search(line)
        if not m:
            continue
        idx = int(m.group(1))
        score = int(m.group(2))
        scores[idx] = score
    return scores


def main() -> None:
    if len(sys.argv) != 3:
        print("Usage: python cmp.py score1.txt score2.txt", file=sys.stderr)
        sys.exit(1)

    p1, p2 = Path(sys.argv[1]), Path(sys.argv[2])
    s1 = parse_scores(p1)
    s2 = parse_scores(p2)

    diffs = []
    total_diff = 0
    for i in range(1, 101):
        diff = s2.get(i, 0) - s1.get(i, 0)
        diffs.append(diff)
        total_diff += diff

    out_lines = []
    out_lines.append(f"{total_diff:+d}")
    for i, diff in enumerate(diffs, start=1):
        out_lines.append(f"#{i} {diff:+d}")

    Path("diff.log").write_text("\n".join(out_lines) + "\n")


if __name__ == "__main__":
    main()
