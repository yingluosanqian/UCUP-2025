#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 ]]; then
  echo "Usage: $0 <solver.py> [input_file]" >&2
  exit 1
fi

solver_path="$1"
input_file="${2:-example.in}"

solver_base="$(basename "${solver_path%.*}")"
input_base="$(basename "${input_file%.*}")"
timestamp="$(date +%s)"

mkdir -p outputs
out_file="outputs/${solver_base}_${input_base}_${timestamp}.out"

python3 evaluate.py --solver "$solver_path" --input "$input_file" --output "$out_file"
