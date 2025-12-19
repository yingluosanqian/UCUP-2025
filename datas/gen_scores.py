#!/usr/bin/env python3
"""
Generate 20 evaluation inputs named score_0 ... score_19 in the datas/ folder.

We reuse the static part from perf_0.in and perturb arrivals/timeouts
deterministically per test to vary difficulty while keeping structure valid.
"""

from __future__ import annotations

import random
from pathlib import Path
from typing import List, Tuple

BASE = Path(__file__).resolve().parent.parent / "perf_0.in"
OUT_DIR = Path(__file__).resolve().parent


def parse_base(path: Path):
    data = path.read_text().split()
    it = iter(data)

    paths: List[List[int]] = [[] for _ in range(8)]
    for i in range(1, 8):
        l = int(next(it))
        paths[i] = [int(next(it)) for _ in range(l)]

    costs: List[List[int]] = [[] for _ in range(21)]
    for node in range(1, 21):
        b = int(next(it))
        costs[node] = [0] + [int(next(it)) for _ in range(b)]

    special = [int(next(it)) for _ in range(8)]
    numcores, cswitch, cr = int(next(it)), int(next(it)), int(next(it))

    subtasks: List[List[Tuple[int, int, int, int, int]]] = []
    for _ in range(5):
        n = int(next(it))
        pkts: List[Tuple[int, int, int, int, int]] = []
        for _ in range(n):
            pid = int(next(it))
            arrive = int(next(it))
            ptype = int(next(it))
            timeout = int(next(it))
            work = int(next(it))
            pkts.append((pid, arrive, ptype, timeout, work))
        subtasks.append(pkts)
    return paths, costs, special, numcores, cswitch, cr, subtasks


def emit(lines: List[str], out_path: Path) -> None:
    out_path.write_text("\n".join(lines) + "\n")


def build_test(idx: int, base):
    paths, costs, special, numcores, cswitch, cr, subtasks = base

    rnd = random.Random(2025 + idx)
    # Mimic original distribution with mild perturbations.
    arrival_shift = (idx % 5 - 2) * 200 + rnd.randint(-50, 50)
    timeout_bump = 200 + rnd.randint(-50, 50)

    lines: List[str] = []
    for i in range(1, 8):
        lines.append(" ".join(map(str, [len(paths[i]), *paths[i]])))
    for node in range(1, 21):
        lines.append(" ".join(map(str, [len(costs[node]) - 1, *costs[node][1:]])))
    lines.append(" ".join(map(str, special)))
    lines.append(f"{numcores} {cswitch} {cr}")

    for pkts in subtasks:
        lines.append(str(len(pkts)))
        for pid, arrive, ptype, timeout, work in pkts:
            new_arrive = max(1, arrive + arrival_shift)
            new_timeout = max(1, timeout + timeout_bump)
            lines.append(f"{pid} {new_arrive} {ptype} {new_timeout} {work}")
    out_path = OUT_DIR / f"score_{idx}"
    emit(lines, out_path)


def main() -> None:
    base = parse_base(BASE)
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    for i in range(20):
        build_test(i, base)
    print("Generated datas/score_0 ... datas/score_19")


if __name__ == "__main__":
    main()
