import argparse
import random
from pathlib import Path
from typing import List

ACC_COST_MIN = [129, 199, 270, 227, 370, 232, 103]
ACC_COST_MAX = [65.7654, 105.039, 149.748, 124.826, 221.341, 133.076, 43.0539]
EPS = 1e-9


def read_header(header_path: Path) -> List[str]:
    header = []
    with header_path.open("r") as f:
        for line in f:
            header.append(line)
    return header


def sample_type_probs() -> List[float]:
    """Randomly generate 7 probabilities that sum to 1."""
    weights = [random.random() + 0.05 for _ in range(7)]
    total = sum(weights)
    return [w / total for w in weights]


def next_arrival(current: int) -> int:
    """
    Generate the next arrival time step.
    - Mostly tight spacing (0-5).
    - Occasionally slightly larger gaps (up to 10).
    """
    if random.random() < 0.35:
        step = random.randint(0, 2)
    elif random.random() < 0.8:
        step = random.randint(0, 5)
    else:
        step = random.randint(6, 10)
    return current + step


def compute_timeout(type_id: int, num_cores: int, step: int) -> int:
    """
    Estimate a reasonable timeout.
    Idea: base cost + slack proportional to expected work / cores.
    Using ACC_COST_MIN as baseline and ACC_COST_MAX as variability.
    """
    base = ACC_COST_MIN[type_id - 1]
    span = ACC_COST_MAX[type_id - 1]
    # More cores should reduce pressure; keep slack modest to avoid trivial passes.
    slack_factor = random.uniform(1.5, 3.5) * num_cores
    timeout = base + slack_factor * random.uniform(400, 900) - max(100 - step, 3) * 100
    return max(1, int(timeout))


def gen_events(n: int, num_cores: int):
    events = []
    t = 0
    probs = sample_type_probs()
    for i in range(n):
        t = next_arrival(t)
        type_id = random.choices(range(1, 8), weights=probs, k=1)[0]
        timeout = compute_timeout(type_id, num_cores, i)
        mask = random.randint(0, 255)
        events.append(f"{i} {t} {type_id} {timeout} {mask}\n")
    return events


def gen(dst: Path, n: int, num_cores: int, header_path: Path, c_switch: int, c_r: int):
    header = read_header(header_path)
    events = gen_events(n, num_cores)

    with dst.open("w") as f:
        for line in header:
            f.write(line)
        f.write(f"{num_cores} {c_switch} {c_r}\n")
        f.write(f"{len(events)}\n")
        for event in events:
            f.write(event)
        # Problem format expects 5 subtasks; we only generate the first one and mark the remaining four as empty.
        for _ in range(4):
            f.write("0\n")


def main():
    parser = argparse.ArgumentParser(description="Generate input data.")
    parser.add_argument("--n", type=int, default=10000, help="Number of events to generate.")
    parser.add_argument("--num-cores", type=int, default=16, help="Number of cores.")
    parser.add_argument(
        "--header",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "heavy_tests" / "header.txt",
        help="Path to header.txt.",
    )
    parser.add_argument("--output", type=Path, default=Path("heavy.in"), help="Output .in path.")
    parser.add_argument("--seed", type=int, default=None, help="Random seed for reproducibility.")
    parser.add_argument("--c-switch", type=int, default=20, help="Context switch cost (matches statement format).")
    parser.add_argument("--c-r", type=int, default=20, help="Read cost (matches statement format).")
    args = parser.parse_args()

    if args.seed is not None:
        random.seed(args.seed)

    gen(args.output, args.n, args.num_cores, args.header, args.c_switch, args.c_r)


if __name__ == "__main__":
    main()
