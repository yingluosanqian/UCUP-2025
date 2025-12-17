import sys
from typing import List, Dict


def read_ints() -> List[int]:
    """Read a line of integers."""
    line = sys.stdin.readline()
    if not line:
        return []
    return list(map(int, line.strip().split()))


def main() -> None:
    paths: List[List[int]] = [[] for _ in range(8)]
    for i in range(1, 8):
        data = read_ints()
        if not data:
            return
        length = data[0]
        paths[i] = data[1 : 1 + length]

    # costs[node][batch_size] -> cost; we only use batch_size == 1
    costs: List[List[int]] = [[] for _ in range(21)]
    for node in range(1, 21):
        data = read_ints()
        if not data:
            return
        b = data[0]
        costs[node] = [0] + data[1 : 1 + b]

    special_cost = read_ints()
    if not special_cost:
        return

    numcores, cswitch, cr = read_ints()
    _ = cswitch  # unused in this naive solver

    for _subtask in range(5):
        n_line = read_ints()
        if not n_line:
            return
        n = n_line[0]

        packets: List[Dict[str, int]] = []
        processed: Dict[int, bool] = {}
        work_cache: Dict[int, int] = {}
        global_time = 0
        core_end: List[int] = [0] * (numcores + 1)
        last_R_time = 0

        while len(processed) < n:
            # If no unprocessed received packets, issue a new R.
            if len(packets) == len(processed):
                receive_t = max(last_R_time + 100, core_end[0] + 1, global_time + 1)
                print(f"R {receive_t}", flush=True)
                p_line = sys.stdin.readline()
                if not p_line:
                    return
                p = int(p_line.strip())
                if p == -1:
                    return
                for _ in range(p):
                    i, arrive, ptype, timeout = read_ints()
                    packets.append(
                        {"id": i, "arrive": arrive, "type": ptype, "timeout": timeout}
                    )
                last_R_time = receive_t
                global_time = receive_t + cr
                core_end[0] = global_time
                # After receiving, loop will proceed to processing if any packets are available.
                continue

            # Process the next packet among received ones by arrival order.
            pending_packets = [pkt for pkt in packets if pkt["id"] not in processed]
            pending_packets.sort(key=lambda x: x["arrive"])
            pkt = pending_packets[0]

            ready_time = max(pkt["arrive"], global_time)
            for node in paths[pkt["type"]]:
                # Query work bits if needed before executing node 8.
                if node == 8 and pkt["id"] not in work_cache:
                    query_t = max(global_time + 1, ready_time)
                    print(f"Q {query_t} {pkt['id']}", flush=True)
                    work_val_line = sys.stdin.readline()
                    if not work_val_line:
                        return
                    work_val = int(work_val_line.strip())
                    if work_val == -1:
                        return
                    work_cache[pkt["id"]] = work_val
                    global_time = query_t
                    ready_time = max(ready_time, global_time)

                start_time = max(global_time + 1, core_end[1] + 1, ready_time)
                if node == 8:
                    work_val = work_cache.get(pkt["id"], 0)
                    extra = sum(
                        ((work_val >> bit) & 1) * special_cost[bit] for bit in range(8)
                    )
                    cost = costs[node][1] + extra
                else:
                    cost = costs[node][1]

                print(f"E {start_time} 1 {node} 1 {pkt['id']}", flush=True)
                core_end[1] = start_time + cost
                global_time = core_end[1]
                ready_time = global_time

            processed[pkt["id"]] = True

        print("F", flush=True)


if __name__ == "__main__":
    main()
