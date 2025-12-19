#!/usr/bin/env bash
set -euo pipefail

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

echo "[run] input=$input_file log=$log_file solver=${solver_cmd[*]}"
python3 interactive_runner.py "$interactor_bin" "$input_file" "$log_file" -- "${solver_cmd[@]}"
