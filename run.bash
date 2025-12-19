#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 ]]; then
  echo "Usage: $0 <solver.(py|cpp|exe)> [input_file] [log_file|eval]" >&2
  exit 1
fi

# Detect eval mode (last arg == eval).
eval_mode=0
if [[ "${!#}" == "eval" ]]; then
  eval_mode=1
  set -- "${@:1:$(($#-1))}"
fi

if [[ $# -lt 1 ]]; then
  echo "Usage: $0 <solver.(py|cpp|exe)> [input_file] [log_file]" >&2
  exit 1
fi

solver_path="$1"
input_file="${2:-example.in}"

mkdir -p outputs
solver_base="$(basename "${solver_path%.*}")"
input_base="$(basename "${input_file%.*}")"
timestamp="$(date +%s)"
log_file="${3:-outputs/${solver_base}_${input_base}_${timestamp}.log}"

# Build interactor if needed.
interactor_bin="./interactor.bin"
if [[ ! -x "$interactor_bin" || interactor.cpp -nt "$interactor_bin" || testlib.h -nt "$interactor_bin" ]]; then
  echo "[build] g++ interactor.cpp -> $interactor_bin"
  g++ -std=c++17 -O2 -pipe interactor.cpp -o "$interactor_bin"
fi

# Prepare solver command.
solver_cmd=()
case "$solver_path" in
  *.py)
    solver_cmd=(python3 "$solver_path")
    ;;
  *.cpp)
    solver_bin="./${solver_base}.bin"
    echo "[build] g++ $solver_path -> $solver_bin"
    g++ -std=c++17 -O2 -pipe -Wall -Werror "$solver_path" -o "$solver_bin"
    solver_cmd=("$solver_bin")
    ;;
  *)
    solver_cmd=("$solver_path")
    ;;
esac

# Evaluation mode: loop over datas/score_{0..19} without cluttering outputs/.
if [[ "$eval_mode" -eq 1 ]]; then
  echo "[mode] eval (datas/score_0 ... score_19)"
  python3 datas/gen_scores.py
  export SOLVER_CMD="$(printf '%q ' "${solver_cmd[@]}")"
  export INTERACTOR_BIN="$interactor_bin"
  python3 - <<'PY'
import concurrent.futures as cf
import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

solver_cmd = shlex.split(os.environ["SOLVER_CMD"])
interactor = Path(os.environ["INTERACTOR_BIN"]).resolve()
runner = Path("interactive_runner.py").resolve()
tests = [Path("datas") / f"score_{i}" for i in range(20)]

for t in tests:
    if not t.exists():
        print(f"Missing test file: {t}", file=sys.stderr)
        sys.exit(1)

def run_one(test: Path):
    fd, tmp = tempfile.mkstemp()
    os.close(fd)
    log_path = Path(tmp)
    cmd = ["python3", str(runner), str(interactor), str(test), str(log_path), "--", *solver_cmd]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    score = 0
    err = None
    if res.returncode != 0:
        err = f"rc={res.returncode}"
    else:
        try:
            lines = [ln.strip() for ln in log_path.read_text().splitlines() if ln.strip()]
            score = int(lines[-1]) if lines else 0
        except Exception as e:
            err = f"log parse error: {e}"
    try:
        log_path.unlink()
    except OSError:
        pass
    return test.name, score, err, res.stdout

max_workers = min(8, (os.cpu_count() or 4))
total = 0
bar_len = len(tests)
done = 0

with cf.ThreadPoolExecutor(max_workers=max_workers) as ex:
    futs = {ex.submit(run_one, t): t for t in tests}
    for fut in cf.as_completed(futs):
        done += 1
        name, score, err, stdout = fut.result()
        if err:
            print(f"[{done:02d}/{bar_len:02d}] {name}: FAIL {err}")
            print(stdout)
            sys.exit(1)
        total += score
        filled = int(done / bar_len * bar_len)
        bar = "[" + "#" * filled + "-" * (bar_len - filled) + "]"
        print(f"{bar} {done:02d}/{bar_len:02d} {name}: {score}  total={total}")

print(f"Total score over {len(tests)} tests: {total}")
PY
  exit 0
fi

echo "[run] input=$input_file log=$log_file solver=${solver_cmd[*]}"
python3 interactive_runner.py "$interactor_bin" "$input_file" "$log_file" -- "${solver_cmd[@]}"
