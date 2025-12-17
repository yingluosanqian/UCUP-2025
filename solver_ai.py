import sys
from typing import List, Dict


def read_ints() -> List[int]:
    line = sys.stdin.readline()
    if not line:
        return []
    return list(map(int, line.strip().split()))


def main() -> None:
    # Static graph data.
    paths: List[List[int]] = [[] for _ in range(8)]
    for i in range(1, 8):
        data = read_ints()
        if not data:
            return
        l = data[0]
        paths[i] = data[1 : 1 + l]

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
    _ = cswitch  # unused
    _ = numcores  # always use core 1

    for _subtask in range(5):
        n_line = read_ints()
        if not n_line:
            return
        n = n_line[0]

        # Receive all packets in one shot at a large timestamp to avoid multiple reads.
        receive_t = 10_000_000
        print(f"R {receive_t}", flush=True)
        p_line = sys.stdin.readline()
        if not p_line:
            return
        p = int(p_line.strip())
        if p == -1:
            return
        packets: List[Dict[str, int]] = []
        for _ in range(p):
            i, arrive, ptype, timeout = read_ints()
            packets.append(
                {"id": i, "arrive": arrive, "type": ptype, "timeout": timeout}
            )
        # If not all packets received, keep calling R just in case.
        while len(packets) < n:
            receive_t = core_end[0] + 1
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

        packets.sort(key=lambda x: x["arrive"])
        global_time = receive_t + cr
        core_end = [global_time, global_time]
        work_cache: Dict[int, int] = {}

        for pkt in packets:
            ready_time = max(pkt["arrive"], global_time)
            for node in paths[pkt["type"]]:
                if node == 8 and pkt["id"] not in work_cache:
                    query_t = max(global_time, ready_time)
                    print(f"Q {query_t} {pkt['id']}", flush=True)
                    work_line = sys.stdin.readline()
                    if not work_line:
                        return
                    work_val = int(work_line.strip())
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

                print(f"E {start_time} 1 {node} 1 {pkt['id']}")
                core_end[1] = start_time + cost
                global_time = core_end[1]
                ready_time = global_time

        print("F", flush=True)


if __name__ == "__main__":
    main()
