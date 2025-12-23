#!/usr/bin/env python3
import argparse
import os
import re
import shutil
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import List, Optional, Tuple
from tqdm import tqdm


SCORE_RE = re.compile(r"judge:\s*points\s+([-+]?\d+(?:\.\d+)?(?:[eE][-+]?\d+)?)")
EPS = 1e-9


def list_files(directory: Path, suffix: str) -> List[Path]:
    return sorted(p for p in directory.glob(f"*{suffix}") if p.is_file())


def extract_score(log_path: Path) -> Optional[float]:
    """Scan the log for a judge score and return the last one seen."""
    last_score: Optional[float] = None
    with log_path.open() as f:
        for line in f:
            match = SCORE_RE.search(line)
            if match:
                try:
                    last_score = float(match.group(1))
                except ValueError:
                    continue
    return last_score


def run_solver(run_script: Path, solver: Path, test_file: Path, log_dir: Path) -> Tuple[Optional[float], Path]:
    log_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w+", suffix=".log", delete=False, dir=log_dir) as tmp:
        log_path = Path(tmp.name)
    try:
        cmd = [str(run_script), str(solver), str(test_file)]
        with log_path.open("w") as log_file:
            result = subprocess.run(
                cmd,
                stdout=log_file,
                stderr=subprocess.STDOUT,
                cwd=run_script.parent,
                check=False,
            )
    except Exception:
        log_path.unlink(missing_ok=True)
        raise

    if result.returncode != 0:
        return None, log_path

    score = extract_score(log_path)
    return score, log_path


def evaluate_test(
    test: Path,
    solvers: List[Path],
    run_script: Path,
    temp_dir: Path,
    max_workers: int,
) -> Tuple[Optional[Tuple[Path, float, Path]], List[Tuple[Path, Optional[float], Path]]]:
    """Run all solvers for a single test in parallel and return best result and all results."""
    results: List[Tuple[Path, Optional[float], Path]] = []

    with ThreadPoolExecutor(max_workers=max_workers) as ex:
        future_map = {
            ex.submit(run_solver, run_script, solver, test, temp_dir): solver for solver in solvers
        }
        for fut in as_completed(future_map):
            solver = future_map[fut]
            try:
                score, log_path = fut.result()
            except Exception:
                continue
            results.append((solver, score, log_path))

    best_score = float("-inf")
    best: Optional[Tuple[Path, float, Path]] = None
    for solver, score, log_path in results:
        if score is None:
            log_path.unlink(missing_ok=True)
            continue
        if score > best_score:
            if best and best[2].exists():
                best[2].unlink()
            best_score = score
            best = (solver, score, log_path)
        else:
            log_path.unlink(missing_ok=True)

    return best, results


def main() -> None:
    parser = argparse.ArgumentParser(description="Run all solvers on all tests and keep the best logs per test.")
    parser.add_argument("--tests-dir", default="tests", type=Path)
    parser.add_argument("--solvers-dir", default="solvers", type=Path)
    parser.add_argument("--run-script", default=Path("./run.bash"), type=Path)
    parser.add_argument("--log-dir", default=Path("autotune/train"), type=Path, help="Where best logs are stored.")
    parser.add_argument("--temp-dir", default=Path("outputs"), type=Path, help="Where temporary logs are written.")
    parser.add_argument(
        "--max-workers",
        type=int,
        default=8,
        help="Parallel workers for running solvers per test (default: min(num_solvers, cpu_count)).",
    )
    args = parser.parse_args()

    run_script = args.run_script.resolve()
    tests_dir = args.tests_dir.resolve()
    solvers_dir = args.solvers_dir.resolve()
    log_dir = args.log_dir.resolve()
    temp_dir = args.temp_dir.resolve()

    tests = list_files(tests_dir, ".in")
    solvers = list_files(solvers_dir, ".cpp")

    if not tests:
        raise SystemExit(f"No .in files found in {tests_dir}")
    if not solvers:
        raise SystemExit(f"No .cpp solvers found in {solvers_dir}")

    temp_dir.mkdir(parents=True, exist_ok=True)
    log_dir.mkdir(parents=True, exist_ok=True)

    cpu_default = os.cpu_count() or 4
    max_workers = args.max_workers or min(len(solvers), cpu_default)
    max_workers = max(1, max_workers)

    summary = []
    for test in tqdm(tests, desc="Running Tests"):
        best, results = evaluate_test(test, solvers, run_script, temp_dir, max_workers)

        for solver, score, _ in results:
            print(f"{test.name}: {solver.stem} -> {score}")

        if best is None:
            print(f"[WARN] No valid score for {test}")
            # Remove any logs left over from failed runs
            for _, _, log_path in results:
                log_path.unlink(missing_ok=True)
            continue

        valid_scores = [score for _, score, _ in results if score is not None]
        best_solver, best_score, best_log = best

        # Removal criteria:
        # 1) all solvers produced score 0 on this test
        all_zero = valid_scores and all(abs(s) <= EPS for s in valid_scores)
        # 2) >=6 solvers reached the best score
        top_count = sum(1 for s in valid_scores if abs(s - best_score) <= EPS)
        if all_zero or top_count >= 6:
            print(f"[REMOVE] Dropping {test} (all_zero={all_zero}, top_count={top_count})")
            for _, _, log_path in results:
                log_path.unlink(missing_ok=True)
            test.unlink(missing_ok=True)
            continue

        best_solver, best_score, best_log = best
        test_stem = test.stem
        solver_stem = best_solver.stem
        target_log = log_dir / f"{test_stem}__{solver_stem}.log"
        shutil.copyfile(best_log, target_log)
        best_log.unlink(missing_ok=True)
        summary.append((test.name, solver_stem, best_score, target_log))

    print("Best solvers per test:")
    for test_name, solver_name, score, log_path in summary:
        print(f"{test_name}: {solver_name} -> {score} ({log_path})")


if __name__ == "__main__":
    main()
