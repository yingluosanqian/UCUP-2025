import argparse
import math
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Tuple


@dataclass
class Packet:
    pid: int
    arrive: int
    ptype: int
    timeout: int
    work: int


@dataclass
class InputData:
    paths: List[List[int]]  # 1-indexed by packet type
    costs: List[List[int]]  # 1-indexed by node, costs[node][batch_size]
    special: List[int]  # 8 ints
    numcores: int
    cswitch: int
    cr: int
    subtasks: List[List[Packet]]


def parse_input(path: Path) -> InputData:
    lines = path.read_text().strip().splitlines()
    it = iter(lines)

    paths: List[List[int]] = [[] for _ in range(8)]
    for i in range(1, 8):
        parts = list(map(int, next(it).split()))
        l = parts[0]
        paths[i] = parts[1 : 1 + l]

    costs: List[List[int]] = [[] for _ in range(21)]
    for node in range(1, 21):
        parts = list(map(int, next(it).split()))
        b = parts[0]
        costs[node] = [0] + parts[1 : 1 + b]

    special = list(map(int, next(it).split()))
    numcores, cswitch, cr = map(int, next(it).split())

    subtasks: List[List[Packet]] = []
    for _ in range(5):
        n = int(next(it))
        pkts: List[Packet] = []
        for _ in range(n):
            pid, arrive, ptype, timeout, work = map(int, next(it).split())
            pkts.append(Packet(pid, arrive, ptype, timeout, work))
        subtasks.append(pkts)

    return InputData(paths, costs, special, numcores, cswitch, cr, subtasks)


def run_solver(input_data: InputData, solver_path: Path, output_path: Path) -> None:
    """Run solver (Python or C++) interactively against the provided data and store its stdout."""

    cmd: List[str]
    cleanup_bin = None
    if solver_path.suffix == ".py":
        cmd = [sys.executable, str(solver_path)]
    elif solver_path.suffix == ".cpp":
        # Compile C++ solver.
        bin_path = solver_path.with_suffix(".bin")
        compile_cmd = [
            "g++",
            "-O2",
            "-std=c++17",
            "-pipe",
            str(solver_path),
            "-o",
            str(bin_path),
        ]
        try:
            subprocess.run(compile_cmd, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        except subprocess.CalledProcessError as e:
            sys.stderr.write("Compilation failed:\n")
            sys.stderr.write(e.stdout.decode(errors="ignore") if isinstance(e.stdout, bytes) else str(e.stdout))
            sys.stderr.write(e.stderr.decode(errors="ignore") if isinstance(e.stderr, bytes) else str(e.stderr))
            sys.exit(1)
        # Ensure the binary is executable.
        try:
            bin_path.chmod(0o755)
        except OSError:
            pass
        cmd = [str(bin_path.resolve())]
        cleanup_bin = bin_path
    else:
        raise ValueError(f"Unsupported solver type: {solver_path}")

    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
        bufsize=1,
    )
    assert proc.stdin and proc.stdout

    out_lines: List[str] = []

    def send(line: str) -> None:
        proc.stdin.write(line + "\n")
        proc.stdin.flush()

    # Send the static part of the input.
    for i in range(1, 8):
        send(" ".join(map(str, [len(input_data.paths[i]), *input_data.paths[i]])))
    for node in range(1, 21):
        cost_line = input_data.costs[node]
        send(" ".join(map(str, [len(cost_line) - 1, *cost_line[1:]])))
    send(" ".join(map(str, input_data.special)))
    send(" ".join(map(str, [input_data.numcores, input_data.cswitch, input_data.cr])))

    subtask_idx = 0
    send(str(len(input_data.subtasks[subtask_idx])))
    pending_packets = list(input_data.subtasks[subtask_idx])
    last_receive_time = 0

    while True:
        line = proc.stdout.readline()
        if not line:
            break
        action = line.strip()
        if not action:
            continue
        out_lines.append(action)
        parts = action.split()
        cmd = parts[0]

        if cmd == "R":
            t = int(parts[1])
            ready = [p for p in pending_packets if last_receive_time < p.arrive <= t]
            pending_packets = [p for p in pending_packets if p not in ready]
            last_receive_time = t
            send(str(len(ready)))
            for p in ready:
                send(f"{p.pid} {p.arrive} {p.ptype} {p.timeout}")
        elif cmd == "Q":
            pid = int(parts[2])
            work_map = {p.pid: p.work for p in input_data.subtasks[subtask_idx]}
            send(str(work_map[pid]))
        elif cmd == "F":
            subtask_idx += 1
            if subtask_idx >= len(input_data.subtasks):
                break
            pending_packets = list(input_data.subtasks[subtask_idx])
            last_receive_time = 0
            send(str(len(pending_packets)))
        # E and any other commands need no immediate response.

    proc.stdin.close()
    proc.wait(timeout=5)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text("\n".join(out_lines) + ("\n" if out_lines else ""))
    # Remove compiled binary if created.
    if cleanup_bin:
        try:
            Path(cleanup_bin).unlink()
        except OSError:
            pass


def evaluate_output(
    input_data: InputData, output_lines: List[str]
) -> Tuple[bool, str, List[int], int, List[str]]:
    paths = input_data.paths
    costs = input_data.costs
    special = input_data.special
    numcores = input_data.numcores
    cswitch = input_data.cswitch
    cr = input_data.cr

    idx = 0  # pointer in output_lines
    subscores: List[int] = []
    details: List[str] = []
    for task_idx, packets in enumerate(input_data.subtasks):
        packet_map: Dict[int, Packet] = {p.pid: p for p in packets}
        received: Dict[int, bool] = {p.pid: False for p in packets}
        ready_time: Dict[int, int] = {}
        path_pos: Dict[int, int] = {p.pid: 0 for p in packets}
        packet_core: Dict[int, int] = {p.pid: -1 for p in packets}
        completed: Dict[int, int] = {}
        queried: Dict[int, bool] = {p.pid: False for p in packets}

        core_end = [0] * (numcores + 1)
        last_receive = 0

        while idx < len(output_lines):
            parts = output_lines[idx].split()
            idx += 1
            if not parts:
                continue
            cmd = parts[0]

            if cmd == "R":
                if len(parts) != 2:
                    return False, f"Subtask {task_idx}: malformed R line", subscores, 0, details
                t = int(parts[1])
                if t < core_end[0]:
                    return (
                        False,
                        f"Subtask {task_idx}: R time {t} before core0 available at core_end[0]={core_end[0]} [t={t}]",
                        subscores,
                        0,
                        details,
                    )
                for p in packets:
                    if last_receive < p.arrive <= t:
                        received[p.pid] = True
                        ready_time[p.pid] = p.arrive
                last_receive = t
                start = t
                end = start + cr
                core_end[0] = end
                # R affects only core 0 timeline; no global ordering enforced.

            elif cmd == "Q":
                if len(parts) != 3:
                    return False, f"Subtask {task_idx}: malformed Q line", subscores, 0, details
                t = int(parts[1])
                pid = int(parts[2])
                if pid not in packet_map:
                    return False, f"Subtask {task_idx}: Q unknown packet {pid} [t={t}]", subscores, 0, details
                pos = path_pos[pid]
                path = paths[packet_map[pid].ptype]
                try:
                    node = path[pos]
                except IndexError:
                    return False, f"Subtask {task_idx}: Q packet {pid} already finished [t={t}]", subscores, 0, details
                if node != 8:
                    return (
                        False,
                        f"Subtask {task_idx}: Q packet {pid} not at node 8 (next={node}) [t={t}]",
                        subscores,
                        0,
                        details,
                    )
                if not received[pid]:
                    return False, f"Subtask {task_idx}: Q packet {pid} not received yet [t={t}]", subscores, 0, details
                if ready_time.get(pid, 0) > t:
                    return False, f"Subtask {task_idx}: Q packet {pid} not ready at {t} [t={t}]", subscores, 0, details
                queried[pid] = True

            elif cmd == "E":
                if len(parts) < 5:
                    return False, f"Subtask {task_idx}: malformed E line", subscores, 0, details
                t = int(parts[1])
                core = int(parts[2])
                node = int(parts[3])
                s = int(parts[4])
                batch = list(map(int, parts[5:]))
                if len(batch) != s:
                    return (
                        False,
                        f"Subtask {task_idx}: E batch size mismatch at time {t} [t={t}]",
                        subscores,
                        0,
                        details,
                    )
                if not (1 <= core <= numcores):
                    return False, f"Subtask {task_idx}: invalid core {core} [t={t}]", subscores, 0, details
                if t < core_end[core]:
                    return (
                        False,
                        f"Subtask {task_idx}: core {core} starts at {t} before its previous end {core_end[core]} [t={t}]",
                        subscores,
                        0,
                        details,
                    )
                switches = 0
                for pid in batch:
                    if pid not in packet_map:
                        return False, f"Subtask {task_idx}: unknown packet {pid} [t={t}]", subscores, 0, details
                    if not received[pid]:
                        return False, f"Subtask {task_idx}: packet {pid} not received [t={t}]", subscores, 0, details
                    path = paths[packet_map[pid].ptype]
                    pos = path_pos[pid]
                    if pos >= len(path) or path[pos] != node:
                        return (
                            False,
                            f"Subtask {task_idx}: packet {pid} not ready for node {node} [t={t}]",
                            subscores,
                            0,
                            details,
                        )
                    if ready_time.get(pid, 0) > t:
                        return (
                            False,
                            f"Subtask {task_idx}: packet {pid} not ready at time {t} [t={t}]",
                            subscores,
                            0,
                            details,
                        )
                    prev_core = packet_core.get(pid, -1)
                    if prev_core != -1 and prev_core != core:
                        switches += 1

                if s >= len(costs[node]):
                    return (
                        False,
                        f"Subtask {task_idx}: cost for node {node} batch {s} missing [t={t}]",
                        subscores,
                        0,
                        details,
                    )
                cost = costs[node][s] + switches * cswitch
                if node == 8:
                    for pid in batch:
                        work = packet_map[pid].work
                        extra = sum(
                            ((work >> bit) & 1) * special[bit] for bit in range(8)
                        )
                        cost += extra
                end_time = t + cost

                for pid in batch:
                    path_pos[pid] += 1
                    packet_core[pid] = core
                    ready_time[pid] = end_time
                    path = paths[packet_map[pid].ptype]
                    if path_pos[pid] == len(path):
                        completed[pid] = end_time

                core_end[core] = end_time

            elif cmd == "F":
                if len(completed) != len(packets):
                    missing = sorted(set(packet_map) - set(completed))
                    return (
                        False,
                        f"Subtask {task_idx}: F before packets completed: {missing} [t={t}]",
                        subscores,
                        0,
                        details,
                    )
                break
            else:
                return False, f"Subtask {task_idx}: unknown command {cmd} [t={t if len(parts)>1 else 'n/a'}]", subscores, 0, details
        else:
            remaining = sorted(set(packet_map) - set(completed))
            snippet = remaining[:10]
            extra = "" if len(remaining) <= 10 else f" (and {len(remaining) - 10} more)"
            return (
                False,
                f"Subtask {task_idx}: output ended before F, remaining packets={len(remaining)}: {snippet}{extra}",
                subscores,
                0,
                details,
            )

        # Compute score for this subtask
        arrive_times = [p.arrive for p in packets]
        dep_times = [completed[p.pid] for p in packets]
        timeout_cnt = sum(
            1 for p in packets if completed[p.pid] - p.arrive > p.timeout
        )
        throughput = 1_000_000 * (len(packets) - 1) / (
            numcores * (max(dep_times) - min(arrive_times))
        )
        timeout_rate = timeout_cnt / len(packets)
        subscore = max(0, math.floor((throughput - 10_000 * timeout_rate) * 100))
        detail_line = (
            f"Subtask {task_idx}: throughput={throughput:.3f}, "
            f"timeoutRate={timeout_rate:.3f}, subscore={subscore}"
        )
        print(detail_line)
        details.append(detail_line)
        subscores.append(subscore)

    if idx != len(output_lines):
        print(f"Note: trailing output lines ignored from index {idx}", file=sys.stderr)

    total_score = sum(subscores)
    return True, "OK", subscores, total_score, details


def main() -> None:
    parser = argparse.ArgumentParser(description="Evaluate solver output against example input.")
    parser.add_argument("--input", "-i", type=Path, default=Path("example.in"))
    parser.add_argument("--output", "-o", type=Path, required=True)
    parser.add_argument("--solver", "-s", type=Path, help="Optional solver script to run")
    args = parser.parse_args()

    data = parse_input(args.input)

    if args.solver:
        print(f"Running solver {args.solver} ...")
        run_solver(data, args.solver, args.output)
        print(f"Solver output saved to {args.output}")

    output_lines = args.output.read_text().strip().splitlines() if args.output.exists() else []
    ok, msg, subscores, total_score, details = evaluate_output(data, output_lines)
    if not ok:
        print(f"Invalid: {msg}")
        sys.exit(1)
    print(f"Total score (sum of subtasks): {total_score}")
    print(f"Evaluation complete: {msg}")

    score_name = args.output.name
    if score_name.endswith(".out"):
        score_name = score_name[: -len(".out")]
    score_path = Path("scores") / f"{score_name}.score"
    score_path.parent.mkdir(parents=True, exist_ok=True)
    score_lines = [
        *details,
        f"subscores: {subscores}",
        f"total: {total_score}",
    ]
    score_path.write_text("\n".join(score_lines) + "\n")
    print(f"Score written to {score_path}")


if __name__ == "__main__":
    main()
