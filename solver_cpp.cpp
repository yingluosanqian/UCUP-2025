/*
 * too big batch cause much more timeout!!!
 */

#include <bits/stdc++.h>

using Path = std::vector<int>;
template <typename T> using Cost = std::vector<T>;
template <typename T> using BigHeap = std::priority_queue<T>;
template <typename T>
using SmallHeap = std::priority_queue<T, std::vector<T>, std::greater<T>>;

constexpr int NUM_OF_PACKET_TYPE = 7;
constexpr int NUM_OF_NODES = 20;
constexpr int NUM_OF_SPECIAL_TASK = 8;
constexpr int SPECIAL_NODE_ID = 7;
constexpr int VeryBigInt = (int)5e8;
constexpr float DeadRT = 2e8f;
constexpr int INF = (int)1e9;

bool is_timeout(float rt) { return rt >= DeadRT; }

int64_t PERF_choose_to_exec = 0;
int64_t PERF_choose_to_exec_full = 0;
int64_t PERF_choose_to_exec_max = 0;
int64_t PERF_batch_full = 0;
int64_t PERF_switch_all = 0;

enum ACTION : int { Exec = 0, Recv = 1, Query = 2, Finish = 3, SKIP = 4 };

template <typename T, typename Heap> struct RmHeap {
  Heap a, b;
  void push(T t) { a.emplace(t); }
  void erase(T t) { b.emplace(t); }
  T top() {
    while (!b.empty() && a.top() == b.top()) {
      a.pop();
      b.pop();
    }
    return a.top();
  }
  void pop() {
    while (!b.empty() && a.top() == b.top()) {
      a.pop();
      b.pop();
    }
    a.pop();
  }
  bool empty() {
    while (!b.empty() && a.top() == b.top()) {
      a.pop();
      b.pop();
    }
    return a.empty();
  }
};

// Core & Core Manager
struct Core {
  int earlist_free_time;
  Core() : earlist_free_time(1) {}

  void exec(int next_avai_time_) { earlist_free_time = next_avai_time_; }
};

struct CoreManager {
  int num_cores;
  std::vector<Core> cores;

  CoreManager() = delete;
  CoreManager(int num_cores_) : num_cores(num_cores_), cores(num_cores) {}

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

  int choose_to_exec(int cur_time) {
    /// TODO: workaround
    for (int i = 0; i < num_cores; i++) {
      if (cur_time >= cores[i].earlist_free_time) {
        return i;
      }
    }
    return -1;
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
  int num_sp = 0;
  int special_mask;
  int special_cost;
  int step;
  const Path &path;
  const Cost<float> &acc_cost;
  bool done;
  float eft = 0.0;

  Packet() = delete;
  Packet(int id_, int arrive_time_, int next_avai_time_, int type_,
         int timeout_, const std::vector<int> &num_sp_, int worst_sp_cost_,
         const std::vector<Path> &paths,
         const std::vector<Cost<float>> &acc_costs_)
      : id(id_), core_id(-1), arrive_time(arrive_time_),
        next_avai_time(next_avai_time_), finish_time(-1), type(type_ - 1),
        timeout(timeout_), num_sp(num_sp_[type]), special_mask(-1),
        special_cost(worst_sp_cost_), step(0), path(paths[type]),
        acc_cost(acc_costs_[type]), done(false) {
    eft = next_avai_time_ + acc_cost[0] + num_sp * special_cost;
  }

  static std::shared_ptr<Packet>
  Read(const std::vector<Path> &paths,
       const std::vector<Cost<float>> &acc_costs_,
       const std::vector<int> &num_sp_, int worst_sp_cost_, int next_avai_time,
       std::istream &in = std::cin) {
    int id, arrive_time, type, timeout;
    in >> id >> arrive_time >> type >> timeout;
    return std::make_shared<Packet>(id, arrive_time, next_avai_time, type,
                                    timeout, num_sp_, worst_sp_cost_, paths,
                                    acc_costs_);
  }

  void exec(int core_id_, int next_avai_time_) {
    core_id = core_id_;
    next_avai_time = next_avai_time_;
    if (path[step] == SPECIAL_NODE_ID) {
      num_sp -= 1;
    }
    step += 1;
    eft = next_avai_time;
    if (step == (int)path.size()) {
      done = true;
    } else {
      eft += acc_cost[step] + num_sp * special_cost;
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
      return path.at(step) == SPECIAL_NODE_ID;
    }
  }

  bool is_finish() const { return done; }

  int get_id() const { return id; }

  int get_core_id() const { return core_id; }

  int get_special_mask() const { return special_mask; }
  int get_special_cost() const { return special_cost; }
  int get_next_node_id() const { return path.at(step); }
  int get_next_avai_time() const { return next_avai_time; }
  float get_eft() const { return eft; }
  float get_remain_time() const {
    float rt = arrive_time + timeout - eft;
    if (rt < 0) {
      return VeryBigInt - eft;
    }
    return rt;
  }
  float get_priority() const { return -get_remain_time(); }

  bool can_exec(int cur_time) const {
    if (need_special_task())
      return false;
    return cur_time >= get_next_avai_time();
  }
};

struct PacketManager {
  using WPid = std::pair<float, int>;

  std::unordered_map<int, std::shared_ptr<Packet>> packets;
  std::vector<BigHeap<WPid>> g_pcks;
  SmallHeap<std::pair<int, int>> buf_pcks;
  int finish_num;
  int c_switch;
  const std::vector<Cost<int>> &costs;
  Cost<int> special_costs_result;
  SmallHeap<std::pair<int, int>> &query_events;

  PacketManager(int c_switch_, const std::vector<Cost<int>> &costs_,
                const Cost<int> &special_costs_,
                SmallHeap<std::pair<int, int>> &query_events_)
      : packets({}), g_pcks(NUM_OF_NODES), buf_pcks(), finish_num(0),
        c_switch(c_switch_), costs(costs_), query_events(query_events_) {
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

  void add(std::shared_ptr<Packet> pck) {
    packets.emplace(pck->get_id(), pck);
    buf_pcks.push({pck->get_next_avai_time(), pck->get_id()});
  }

  void exec(const std::vector<int> &packet_ids, int core_id,
            int next_avai_time) {
    auto exec_once = [&](int id) {
      auto &pck_ptr = packets[id];
      // std::cerr << "[exec] id=" << id << std::endl;
      // remove from origin heap
      pck_ptr->exec(core_id, next_avai_time);
      if (pck_ptr->need_special_task()) {
        query_events.push({next_avai_time, id});
      } else {
        if (pck_ptr->is_finish()) {
          packets.erase(id);
          finish_num += 1;
        } else {
          buf_pcks.push({pck_ptr->get_next_avai_time(), pck_ptr->get_id()});
        }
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
    int overhead = core_overhead;
    for (auto id : packet_ids) {
      const auto &ptr = packets.at(id);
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

  void load_pck_buffer(int cur_time) {
    while (!buf_pcks.empty()) {
      auto [ready_time, pid] = buf_pcks.top();
      if (ready_time > cur_time)
        break;
      buf_pcks.pop();
      auto pck_ptr = packets.at(pid);
      g_pcks[pck_ptr->get_next_node_id()].push({pck_ptr->get_priority(), pid});
    }
  }

  bool can_exec(int cur_time) {
    load_pck_buffer(cur_time);
    for (int i = 0; i < NUM_OF_NODES; i++) {
      if (false == g_pcks[i].empty())
        return true;
    }
    return false;
  }

  std::pair<int, std::vector<int>> choose_to_exec(int cur_time) {
    /// TODO: workaround
    auto batched_naive = [&]() -> std::pair<int, std::vector<int>> {
      // Choose a node_id to exec
      float best_priority;
      int gid = -1;
      for (int i = 0; i < NUM_OF_NODES; i++) {
        if (g_pcks[i].empty())
          continue;
        auto [priority, _] = g_pcks[i].top();
        if (gid == -1 || priority > best_priority) {
          best_priority = priority;
          gid = i;
        }
      }

      // Choose a batch num to exec
      const auto &cost = costs[gid];
      int max_batch = cost.size();
      auto &tar_pcks = g_pcks[gid];

      int best_batch = -1;
      float best_score = 0;
      std::vector<std::pair<float, int>> poped;
      for (int i = 0; i < max_batch; i++) {
        if (tar_pcks.empty())
          break;
        poped.emplace_back(tar_pcks.top());
        tar_pcks.pop();
      }
      int num_poped = poped.size();
      for (int i = 0; i < num_poped; i++) {
        // calc current score
        float cur_cost = cost[i];
        int num_timeout = 0;
        for (int j = 0; j <= i; j++) {
          float rt = -poped[j].first;
          if (j <= i) {
            float ex_cost = cur_cost - cost[0];
            if (!is_timeout(rt) && rt - ex_cost < 0) {
              num_timeout += 1;
            }
          } else {
            float ex_cost = cur_cost;
            if (!is_timeout(rt) && rt - ex_cost < 0) {
              num_timeout += 1;
            }
          }
        }
        float score = -num_timeout;
        if (best_batch == -1 || score >= best_score) {
          best_batch = i + 1;
          best_score = score;
        }
      }
      while (poped.size() > best_batch) {
        tar_pcks.push(poped.back());
        poped.pop_back();
      }
      std::vector<int> exec_ids;
      for (auto [_, id] : poped)
        exec_ids.emplace_back(id);
      return {gid, exec_ids};
    };

    load_pck_buffer(cur_time);
    return batched_naive();
  }

  void deal_query(int packet_id, int special_mask) {
    auto &pck_ptr = packets.at(packet_id);
    pck_ptr->update_mask(special_mask, special_costs_result[special_mask]);
    buf_pcks.push({pck_ptr->get_next_avai_time(), pck_ptr->get_id()});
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
  std::vector<int> num_sp(NUM_OF_NODES, 0);
  int worst_sp_cost = 0;

  auto read_info = [&]() {
    // Packet Path
    for (int type_id = 0; type_id < NUM_OF_PACKET_TYPE; type_id++) {
      auto &path = paths[type_id];
      int len;
      std::cin >> len;
      path.resize(len);
      for (auto &node_id : path) {
        std::cin >> node_id;
        node_id--;
        if (node_id == SPECIAL_NODE_ID)
          num_sp[type_id]++;
      }
    }

    // Costs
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
      worst_sp_cost += cost;
    }

    // Avg Cost
    for (int node_id = 0; node_id < NUM_OF_NODES; node_id++) {
      auto &cost = costs[node_id];
      avg_costs[node_id] = cost[0];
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
    SmallHeap<int> recv_events, exec_events, finish_events;
    using QueryInfo = std::pair<int, int>;
    SmallHeap<QueryInfo> query_events;
    CoreManager core_manager(num_cores);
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
        auto ptr = Packet::Read(paths, acc_costs, num_sp, worst_sp_cost,
                                cur_time + c_r);
        packet_manager.add(ptr);
      }
      recv_manager.recv(cur_time);
      // err_s << "success, next_avai: " << last_recv_time << std::endl;
      return false;
    };

    // Exec
    auto do_exec = [&](int cur_time) -> bool {
      /// TODO: workaround
      auto core_id = core_manager.choose_to_exec(cur_time);
      auto [node_id, exec_id] = packet_manager.choose_to_exec(cur_time);
      int batch = exec_id.size();

      PERF_batch_full += batch;
      // std::cerr << "E cur_time=" << cur_time << " core_id=" << core_id + 1
      //           << " node_id=" << node_id + 1 << " batch=" << batch;
      out_s << "E " << cur_time << ' ' << core_id + 1 << ' ' << node_id + 1
            << ' ' << batch;
      for (auto id : exec_id) {
        // std::cerr << " id=" << id;
        out_s << ' ' << id;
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

      packet_manager.deal_query(packet_id, bitmap);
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
    //           << " switch_pct:" << (PERF_batch_full * 20.0) /
    //           ((float)last_time * num_cores)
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
