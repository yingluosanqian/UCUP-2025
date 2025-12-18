/*
 * more precise computation for eft (considerate node 8)
 * RE might be caused by the assertion!!!
 * too big batch cause much more timeout!!!
 */

#include <bits/stdc++.h>

using Path = std::vector<int>;
template <typename T> using Cost = std::vector<T>;

constexpr int NUM_OF_PACKET_TYPE = 7;
constexpr int NUM_OF_NODES = 20;
constexpr int NUM_OF_SPECIAL_TASK = 8;
constexpr int SPECIAL_NODE_ID = 7;
constexpr int INF = (int)1e9;

int64_t PERF_choose_to_exec = 0;
int64_t PERF_choose_to_exec_full = 0;
int64_t PERF_choose_to_exec_max = 0;
int64_t PERF_batch_full = 0;
int64_t PERF_switch_all = 0;

enum ACTION : int { Exec = 0, Recv = 1, Query = 2, Finish = 3, SKIP = 4 };

// Core & Core Manager
struct Core {
  int earlist_free_time;
  const Cost<int> &cost;
  Core() = delete;
  Core(const Cost<int> &cost_) : earlist_free_time(1), cost(cost_) {}

  void exec(int next_avai_time_) { earlist_free_time = next_avai_time_; }
};

struct CoreManager {
  int num_cores;
  std::vector<Core> cores;

  CoreManager() = delete;
  CoreManager(int num_cores_, const std::vector<Cost<int>> &costs_)
      : num_cores(num_cores_) {
    for (int i = 0; i < num_cores; i++) {
      cores.emplace_back(costs_[i]);
    }
  }

  bool has_empty_core(int cur_time) const {
    for (int i = 0; i < num_cores; i++) {
      if (cur_time >= cores[i].earlist_free_time) {
        // std::cerr << "[Has Empty Core] cur_time=" << cur_time << " i=" << i
        //           << " eft=" << cores[i].earlist_free_time << std::endl;
        return true;
      }
    }
    return false;
  }

  std::pair<int, int> choose_to_exec(int cur_time) {
    /// TODO: workaround
    for (int i = 0; i < num_cores; i++) {
      if (cur_time >= cores[i].earlist_free_time) {
        return std::make_pair(i, cores[i].cost.size());
      }
    }
    return {-1, -1};
  }

  void exec(int core_id, int next_avai_time) {
    cores[core_id].exec(next_avai_time);
  }
};

// Packet & Packet Manager
struct Packet {
  int id;
  int core_id;
  int arrive_time;
  int next_avai_time;
  int finish_time;
  int type;
  int timeout;
  int special_mask;
  int special_cost;
  int step;
  const Path &path;
  const Cost<float> &acc_cost;
  bool done;
  int eft = 0;

  Packet() = delete;
  Packet(int id_, int arrive_time_, int next_avai_time_, int type_,
         int timeout_, const std::vector<Path> &paths,
         const std::vector<Cost<float>> &acc_costs_)
      : id(id_), core_id(-1), arrive_time(arrive_time_),
        next_avai_time(next_avai_time_), finish_time(-1), type(type_ - 1),
        timeout(timeout_), special_mask(-1), step(0), path(paths[type]),
        acc_cost(acc_costs_[type]), done(false) {
    eft = next_avai_time_ + acc_cost[0];
  }

  static std::shared_ptr<Packet>
  Read(const std::vector<Path> &paths,
       const std::vector<Cost<float>> &acc_costs_, int next_avai_time,
       std::istream &in = std::cin) {
    int id, arrive_time, type, timeout;
    in >> id >> arrive_time >> type >> timeout;
    return std::make_shared<Packet>(id, arrive_time, next_avai_time, type,
                                    timeout, paths, acc_costs_);
  }

  void exec(int core_id_, int next_avai_time_) {
    core_id = core_id_;
    next_avai_time = next_avai_time_;
    step += 1;
    eft = next_avai_time;
    if (step == (int)path.size()) {
      done = true;
    } else {
      eft += acc_cost[step];
    }
  }

  void update_mask(int mask, int special_cost_) {
    special_mask = mask;
    special_cost = special_cost_;
  }

  bool need_special_task() const {
    if (special_mask != -1 || done)
      return false;
    else {
      // std::cerr << "[Check]: id=" << id << " type=" << type << " step=" <<
      // step
      //           << std::endl;
      return path.at(step) == SPECIAL_NODE_ID;
    }
  }

  bool finish() const { return done; }

  int get_id() const { return id; }

  int get_core_id() const { return core_id; }

  int get_special_mask() const { return special_mask; }
  int get_special_cost() const { return special_cost; }
  int get_next_node_id() const { return path.at(step); }
  int get_next_avai_time() const { return next_avai_time; }
  int get_eft() const { return eft; }
  int get_remain_time() const {
    int rt = arrive_time + timeout - eft;
    // /// TODO: try a try
    // if (rt <= 0)
    //   return INF / 2;
    return rt;
  }

  bool can_exec(int cur_time) const {
    if (need_special_task())
      return false;
    return cur_time >= get_next_avai_time();
  }
};

struct PacketManager {
  std::unordered_map<int, std::shared_ptr<Packet>> packets;
  int finish_num;
  int c_switch;
  const std::vector<Cost<int>> &costs;
  Cost<int> special_costs_result;
  using QueryEvents =
      std::priority_queue<std::pair<int, int>, std::vector<std::pair<int, int>>,
                          std::greater<std::pair<int, int>>>;
  QueryEvents &query_events;

  PacketManager(int c_switch_, const std::vector<Cost<int>> &costs_,
                const Cost<int> &special_costs_, QueryEvents &query_events_)
      : packets({}), finish_num(0), c_switch(c_switch_), costs(costs_),
        query_events(query_events_) {
    special_costs_result.resize(1 << NUM_OF_SPECIAL_TASK);
    for (int i = 0; i < (1 << NUM_OF_SPECIAL_TASK); i++) {
      int cost = 0;
      for (int j = 0; j < NUM_OF_SPECIAL_TASK; j++) {
        if (i >> j & 1) {
          cost += special_costs_[j];
        }
      }
      special_costs_result[i] = cost;
    }
  }

  void add(std::shared_ptr<Packet> packet) {
    packets.emplace(packet->id, packet);
  }

  void exec(const std::vector<int> &packet_ids, int core_id,
            int next_avai_time) {
    auto exec_once = [&](int id) {
      auto &packet_ptr = packets[id];
      // std::cerr << "[exec] id=" << id << std::endl;
      packet_ptr->exec(core_id, next_avai_time);
      if (packet_ptr->need_special_task()) {
        // std::cerr << "[Insert]" << std::endl;
        query_events.push({next_avai_time, id});
      }
      if (packet_ptr->finish()) {
        packets.erase(id);
        finish_num += 1;
      }
    };

    for (auto id : packet_ids) {
      exec_once(id);
    }
  }

  int eval_overhead(int core_id, int node_id,
                    const std::vector<int> &packet_ids) const {
    int batch = packet_ids.size();
    int core_overhead = costs[node_id][batch - 1];
    // std::cerr << "node_id=" << node_id << " batch-1=" << batch - 1 << "
    // core_overhead=" << core_overhead << std::endl;
    int overhead = core_overhead;
    for (auto id : packet_ids) {
      const auto &ptr = packets.at(id);
      // std::cerr << "prev_id=" << ptr->get_core_id() << " cur_id=" << core_id
      //           << std::endl;
      if (ptr->get_core_id() != core_id) {
        overhead += c_switch;
        /// @Perf
        PERF_switch_all += 1;
      }
      if (node_id == SPECIAL_NODE_ID) {
        overhead += ptr->get_special_cost();
      }
    }
    return overhead;
  }

  bool can_exec(int cur_time) {
    /// TODO: workaround
    PERF_choose_to_exec += 1;
    PERF_choose_to_exec_full += packets.size();
    PERF_choose_to_exec_max =
        std::max(PERF_choose_to_exec_max, (int64_t)packets.size());
    for (auto &[_, ptr] : packets) {
      if (ptr->can_exec(cur_time)) {
        return true;
      }
    }
    return false;
  }

  std::pair<int, std::vector<int>> choose_to_exec(int cur_time, int max_batch) {
    /// TODO: workaround
    /// Strategy 1: EFT strategy
    auto get_largest_eft = [&]() -> int {
      int largest_eft = -1, best_id = -1;
      for (auto &[id, ptr] : packets) {
        if (ptr->can_exec(cur_time)) {
          int eft = ptr->get_eft();
          if (largest_eft == -1 || eft > largest_eft) {
            largest_eft = eft;
            best_id = id;
          }
        }
      }
      return best_id;
    };

    /// Strategy 2: remain time strategy
    auto get_least_rt = [&]() -> std::pair<int, std::vector<int>> {
      int least_rt = INF, best_id = -1, node_id = -1;
      for (auto &[id, ptr] : packets) {
        if (ptr->can_exec(cur_time)) {
          int rt = ptr->get_remain_time();
          if (rt < least_rt) {
            least_rt = rt;
            best_id = id;
            node_id = ptr->get_next_node_id();
          }
        }
      }
      return {node_id, {best_id}};
    };

    auto batched_naive = [&]() -> std::pair<int, std::vector<int>> {
      std::vector<std::vector<std::shared_ptr<Packet>>> grouped_packets(
          NUM_OF_NODES);
      for (auto &[idx, ptr] : packets) {
        if (false == ptr->can_exec(cur_time))
          continue;
        int node_id = ptr->get_next_node_id();
        grouped_packets[node_id].push_back(ptr);
      }

      // Choose a largest batch
      float least_avg_rt = INF;
      int group_id = -1;
      for (int i = 0; i < NUM_OF_NODES; i++) {
        int sz = grouped_packets[i].size();
        int avg_rt = INF;
        for (auto x : grouped_packets[i]) {
          avg_rt = std::min(avg_rt, x->get_remain_time());
        }
        if (sz > 0) {
          // std::cerr << "node_id=" << i << " avg_rt=" << avg_rt << " size=" <<
          // sz
          //           << std::endl;
          if (avg_rt < least_avg_rt) {
            least_avg_rt = avg_rt;
            group_id = i;
          }
        }
      }
      int max_batch = costs[group_id].size();
      auto &tar_pcks = grouped_packets[group_id];
      if ((int)tar_pcks.size() > max_batch) {
        std::sort(tar_pcks.begin(), tar_pcks.end(), [&](auto lhs, auto rhs) {
          return lhs->get_remain_time() < rhs->get_remain_time();
        });
        tar_pcks.resize(max_batch);
      }
      std::vector<int> tar_pcks_id(tar_pcks.size());
      for (int i = 0; i < (int)tar_pcks.size(); i++) {
        tar_pcks_id[i] = tar_pcks[i]->get_id();
      }
      return {group_id, tar_pcks_id};
    };

    // int packet_id = get_largest_eft();
    // return get_least_rt();
    return batched_naive();
  }

  void update_mask(int packet_id, int special_mask) {
    auto &packet_ptr = packets[packet_id];
    packet_ptr->update_mask(special_mask, special_costs_result[special_mask]);
  }

  int get_finish_num() const { return finish_num; }
};

class RecvManager {
private:
  int c_r;
  int next_avai_time = 0;

public:
  RecvManager() = delete;
  RecvManager(int c_r_) : c_r(c_r_) {}

  bool cound_recv(int cur_time) const { return cur_time >= next_avai_time; }

  void recv(int cur_time) { next_avai_time = cur_time + c_r; }

  int get_next_avai_time() const { return next_avai_time; }
};

// Main
int main() {
  // auto& out_s = std::cout;
  auto &out_s = std::cout;
  // auto &err_s = std::cerr;

  // Problem Config
  std::vector<Path> paths(NUM_OF_PACKET_TYPE);
  std::vector<Cost<int>> costs(NUM_OF_NODES);
  Cost<float> avg_costs(NUM_OF_NODES);
  std::vector<Cost<float>> acc_costs(NUM_OF_PACKET_TYPE);
  Cost<int> special_costs(NUM_OF_SPECIAL_TASK);
  int num_cores, c_switch, c_r;

  auto read_info = [&]() {
    // Packet Path
    for (auto &path : paths) {
      int len;
      std::cin >> len;
      path.resize(len);
      for (auto &node_id : path) {
        std::cin >> node_id;
        node_id--;
      }
    }

    // Computation Graph
    for (int node_id = 0; node_id < NUM_OF_NODES; node_id++) {
      auto &cost = costs[node_id];
      int batch;
      std::cin >> batch;
      cost.resize(batch);
      for (int batch_id = 0; batch_id < batch; batch_id++) {
        std::cin >> cost[batch_id];
      }
    }

    // Special Cost
    for (auto &cost : special_costs) {
      std::cin >> cost;
    }

    // Avg Cost
    for (int node_id = 0; node_id < NUM_OF_NODES; node_id++) {
      auto &cost = costs[node_id];
      int batch = cost.size();
      for (int batch_id = 0; batch_id < batch; batch_id++) {
        avg_costs[node_id] += (float)cost[batch_id] / (batch_id + 1);
      }
      avg_costs[node_id] /= batch;
      if (node_id == SPECIAL_NODE_ID) {
        avg_costs[node_id] +=
            std::accumulate(special_costs.begin(), special_costs.end(), 0.0) /
            2;
      }
    }

    // Acc Cost
    for (int type_id = 0; type_id < NUM_OF_PACKET_TYPE; type_id++) {
      auto &acc_cost = acc_costs[type_id];
      const auto &path = paths[type_id];

      int len = path.size();
      acc_cost.resize(len);
      for (int i = len - 1; i >= 0; i--) {
        if (i == len - 1) {
          acc_cost[i] = avg_costs[path[i]];
        } else {
          acc_cost[i] = acc_cost[i + 1] + avg_costs[path[i]];
        }
      }
    }

    // Machine Info
    std::cin >> num_cores >> c_switch >> c_r;
  };

  auto solve_subtask = [&]() {
    int num_packets = 0;
    std::cin >> num_packets;

    // Perf Counter
    int num_exec = 0;
    int num_event = 0;

    // Machine Runtime Info
    std::priority_queue<int, std::vector<int>, std::greater<int>> recv_events,
        exec_events, finish_events;
    using QueryInfo = std::pair<int, int>;
    std::priority_queue<QueryInfo, std::vector<QueryInfo>,
                        std::greater<QueryInfo>>
        query_events;
    CoreManager core_manager(num_cores, costs);
    PacketManager packet_manager(c_switch, costs, special_costs, query_events);
    RecvManager recv_manager(c_r);

    auto initialize_events = [&]() {
      recv_events.push(0);
      for (int i = 0; i < num_cores; i++)
        exec_events.push(c_r);
    };

    // Choose Current Action
    auto choose_cur_action = [&](int last_time) -> std::pair<ACTION, int> {
      int recv_et = recv_events.empty() ? INF : recv_events.top();
      int exec_et = exec_events.empty() ? INF : exec_events.top();
      auto [query_et, _] =
          query_events.empty() ? std::make_pair(INF, -1) : query_events.top();
      int finish_et = finish_events.empty() ? INF : finish_events.top();
      recv_et = std::max(recv_et, last_time + 1);
      exec_et = std::max(exec_et, last_time + 1);
      query_et = std::max(query_et, last_time + 1);
      finish_et = std::max(finish_et, last_time + 1);

      // Finish first
      if (packet_manager.get_finish_num() == num_packets) {
        return {ACTION::Finish, finish_et};
      }

      // Try query
      if (query_et <= recv_et && query_et <= exec_et) {
        if (query_et != INF)
          return {ACTION::Query, query_et};
      }

      // Try recv
      if (recv_et <= exec_et) {
        if (recv_et != INF) {
          // pop this event
          recv_events.pop();

          if (recv_manager.cound_recv(recv_et)) {
            return {ACTION::Recv, recv_et};
          }
        }
      }

      // Try exec
      if (exec_et != INF) {
        // assert(core_manager.has_empty_core(exec_et));
        // pop this event
        exec_events.pop();

        if (packet_manager.can_exec(exec_et)) {
          return {ACTION::Exec, exec_et};
        }
        if (recv_et != INF) {
          exec_events.push(recv_et + c_r);
        } else {
          int next_avai_time = recv_manager.get_next_avai_time();
          recv_events.push(next_avai_time);
          exec_events.push(next_avai_time + 1);
        }
      }
      return {ACTION::SKIP, last_time};
    };

    // Recv
    auto do_recv = [&](int cur_time) -> bool {
      out_s << "R " << cur_time << std::endl;
      // err_s << "R " << cur_time << std::endl;
      int p;
      std::cin >> p;
      for (int i = 0; i < p; i++) {
        auto ptr = Packet::Read(paths, acc_costs, cur_time + c_r);
        packet_manager.add(ptr);
      }
      recv_manager.recv(cur_time);
      // err_s << "success, next_avai: " << last_recv_time << std::endl;
      return false;
    };

    // Exec
    auto do_exec = [&](int cur_time) -> bool {
      /// TODO: workaround
      auto [core_id, max_batch] = core_manager.choose_to_exec(cur_time);
      auto [node_id, exec_id] =
          packet_manager.choose_to_exec(cur_time, max_batch);
      int batch = exec_id.size();

      PERF_batch_full += batch;
      out_s << "E " << cur_time << ' ' << core_id + 1 << ' ' << node_id + 1
            << ' ' << batch;
      // std::cerr << "E cur_time=" << cur_time << " core_id=" << core_id + 1
      //           << " node_id=" << node_id + 1 << " batch=" << batch;
      for (auto id : exec_id) {
        out_s << ' ' << id;
        // std::cerr << " id=" << id;
      }
      out_s << std::endl;
      // std::cerr << std::endl;

      int overhead = packet_manager.eval_overhead(core_id, node_id, exec_id);
      int next_avai_time = cur_time + overhead;
      packet_manager.exec(exec_id, core_id, next_avai_time);
      core_manager.exec(core_id, next_avai_time);

      // update events
      recv_events.push(next_avai_time - c_r);
      exec_events.push(next_avai_time);

      return false;
    };

    // Query
    auto do_query = [&](int cur_time) -> bool {
      // Pop event queue
      auto [_, packet_id] =
          query_events.empty() ? std::make_pair(INF, -1) : query_events.top();
      query_events.pop();

      out_s << "Q " << cur_time << ' ' << packet_id << std::endl;
      // err_s << "Q " << cur_time << " packet_id=" << packet_id << std::endl;
      int bitmap;
      std::cin >> bitmap;

      packet_manager.update_mask(packet_id, bitmap);
      return false;
    };

    // Finish
    auto do_finish = [&](int cur_time) -> bool {
      out_s << "F" << std::endl;
      return true;
    };

    // dispatch
    auto dispatch = [&](ACTION action, int cur_time) -> bool {
      num_event += 1;
      if (action == ACTION::Recv) {
        // std::cerr << "cur_time=" << cur_time << " Recv" << std::endl;
        return do_recv(cur_time);
      } else if (action == ACTION::Exec) {
        num_exec += 1;
        // std::cerr << "cur_time=" << cur_time << " Exec" << std::endl;
        return do_exec(cur_time);
      } else if (action == ACTION::Query) {
        // std::cerr << "cur_time=" << cur_time << " Query" << std::endl;
        return do_query(cur_time);
      } else if (action == ACTION::Finish) {
        // std::cerr << "cur_time=" << cur_time << " Finish" << std::endl;
        return do_finish(cur_time);
      } else if (action == ACTION::SKIP) {
        // std::cerr << "cur_time=" << cur_time << " Skip" << std::endl;
        return false;
      }
      return true;
    };

    // Initialize
    initialize_events();
    int last_time = 0;
    while (true) {
      auto [action, cur_time] = choose_cur_action(last_time);
      auto done = dispatch(action, cur_time);
      last_time = cur_time;

      if (done)
        break;
    };

    // std::cerr << "num_event:" << num_event << " num_exec:" << num_exec
    //           << " num_cost:" << 1.0 * PERF_choose_to_exec / num_exec
    //           << " num_cost_full:" << 1.0 * PERF_choose_to_exec_full /
    //           num_exec
    //           << " num_cost_max:" << PERF_choose_to_exec_max
    //           << " num_avg_batch:" << 1.0 * PERF_batch_full / num_exec
    //           << " switch_time:" << PERF_batch_full * 20
    //           << " switch_pct:" << (PERF_batch_full * 20.0) / ((float)last_time * num_cores)
    //           << std::endl;
  };

  // Solve
  auto solve = [&]() {
    // Read Info
    read_info();

    // Solve Subtask
    for (int i = 0; i < 5; i++) {
      PERF_choose_to_exec = 0;
      PERF_choose_to_exec_full = 0;
      PERF_choose_to_exec_max = 0;
      PERF_batch_full = 0;
      PERF_switch_all = 0;
      solve_subtask();
    }
  };

  // Run solver
  solve();

  return 0;
}
