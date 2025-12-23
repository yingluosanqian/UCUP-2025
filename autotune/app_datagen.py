#!/usr/bin/env python3
"""
Generate multiple .in files with varying parameters, evaluate them with two solvers,
and drop weak cases (both solvers score 0 or both scores identical).
"""
import argparse
import os
import random
import subprocess
import tempfile
from pathlib import Path
from typing import List, Optional, Tuple
import shutil
import re
from tqdm import tqdm

SCORE_RE = re.compile(r"judge:\s*points\s+([-+]?\d+(?:\.\d+)?(?:[eE][-+]?\d+)?)")


def parse_score(log_path: Path) -> Optional[float]:
    last = None
    try:
        with log_path.open() as f:
            for line in f:
                m = SCORE_RE.search(line)
                if m:
                    try:
                        last = float(m.group(1))
                    except ValueError:
                        continue
    except OSError:
        return None
    return last


def run_solver(run_script: Path, solver: Path, input_file: Path, log_dir: Path) -> Optional[float]:
    log_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(delete=False, dir=log_dir, suffix=".log") as tmp:
        log_path = Path(tmp.name)
    try:
        cmd = [str(run_script), str(solver), str(input_file)]
        with log_path.open("w") as f:
            subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, cwd=run_script.parent, check=False)
        return parse_score(log_path)
    finally:
        # Clean up the temporary log regardless of parse success.
        log_path.unlink(missing_ok=True)


def generate_case(
    datagen_script: Path,
    output_dir: Path,
    n: int,
    num_cores: int,
    seed: int,
    header: Path,
) -> Path:
    output_dir.mkdir(parents=True, exist_ok=True)
    out_path = output_dir / f"gen_n{n}_c{num_cores}_s{seed}.in"
    cmd = [
        "python3",
        str(datagen_script),
        "--n",
        str(n),
        "--num-cores",
        str(num_cores),
        "--seed",
        str(seed),
        "--header",
        str(header),
        "--output",
        str(out_path),
    ]
    subprocess.run(cmd, check=True)
    return out_path


def main():
    parser = argparse.ArgumentParser(description="Auto-generate and filter .in files with solver checks.")
    parser.add_argument("--datagen", type=Path, default=Path(__file__).resolve().parent / "datagen.py")
    parser.add_argument("--run-script", type=Path, default=Path(__file__).resolve().parent.parent / "run.bash")
    parser.add_argument("--header", type=Path, default=Path(__file__).resolve().parent.parent / "heavy_tests" / "header.txt")
    parser.add_argument("--output-dir", type=Path, default=Path("generated_cases"))
    parser.add_argument("--log-dir", type=Path, default=Path("outputs"))
    parser.add_argument("--n-values", type=int, nargs="+", default=[10000])
    parser.add_argument("--core-values", type=int, nargs="+", default=[32])
    parser.add_argument("--cases", type=int, default=100, help="Number of cases to generate (random combos).")
    parser.add_argument("--seed", type=int, default=None, help="Master seed.")
    parser.add_argument("--solver-a", type=Path, default=Path("solvers/solver_1_1_plus.cpp"))
    parser.add_argument("--solver-b", type=Path, default=Path("solvers/solver_2_1.cpp"))
    args = parser.parse_args()

    if args.seed is not None:
        random.seed(args.seed)

    run_script = args.run_script.resolve()
    datagen_script = args.datagen.resolve()
    header = args.header.resolve()
    output_dir = args.output_dir.resolve()
    log_dir = args.log_dir.resolve()
    solver_a = args.solver_a.resolve()
    solver_b = args.solver_b.resolve()

    keepers: List[Tuple[Path, float, float]] = []
    for idx in tqdm(range(args.cases), desc="cases"):
        n = random.choice(args.n_values)
        cores = random.choice(args.core_values)
        seed = random.randint(1, 1_000_000)
        try:
            case_path = generate_case(datagen_script, output_dir, n, cores, seed, header)
        except subprocess.CalledProcessError as e:
            print(f"[WARN] datagen failed (idx={idx}): {e}")
            continue

        score_a = run_solver(run_script, solver_a, case_path, log_dir)
        score_b = run_solver(run_script, solver_b, case_path, log_dir)
        print(f"[CASE] {case_path.name} -> A:{score_a}  B:{score_b}")

        if (score_a is None or score_a == 0) and (score_b is None or score_b == 0):
            print(f"[DROP] both scores zero/None, removing {case_path}")
            case_path.unlink(missing_ok=True)
            continue
        if score_a is not None and score_b is not None and abs(score_a - score_b) < 1e-9:
            print(f"[DROP] identical scores, removing {case_path}")
            case_path.unlink(missing_ok=True)
            continue

        keepers.append((case_path, score_a or 0, score_b or 0))

    print("\nKept cases:")
    for path, sa, sb in keepers:
        print(f"{path} -> solver_a={sa}, solver_b={sb}")


if __name__ == "__main__":
    main()
