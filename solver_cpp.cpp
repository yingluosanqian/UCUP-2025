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
constexpr int VeryBig = (int)5e8;
constexpr int TimeOutLine = (int)2e8;
constexpr int INF = (int)1e9;

bool is_timeout(float rt) { return rt < 0 || rt > TimeOutLine; }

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
        return true;
      }
    }
    return false;
  }

  std::pair<int, int> choose_to_exec(int cur_time) {
    constexpr int K = 2;
    std::pair<int, int> k_min[K] = {{-1, -1}, {-1, -1}}; // time, core_id
    for (int i = 0; i < num_cores; i++) {
      auto t = std::make_pair(cores[i].earlist_free_time, i);
      for (int j = 0; j < K; j++) {
        if (k_min[j].first == -1 || t <= k_min[j])
          std::swap(t, k_min[j]);
      }
    }
    return {k_min[0].second, k_min[1].first};
  }

  void exec(int core_id, int next_avai_time) {
    cores[core_id].exec(next_avai_time);
  }
};

struct GlobalInfo {
  int num_cores;
  int c_switch;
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
  const GlobalInfo &global_info;
  int num_sp;
  int special_mask;
  int special_cost;
  int step;
  const Path &path;
  const Cost<float> &acc_cost;
  bool done;

  Packet() = delete;
  Packet(int id_, int arrive_time_, int next_avai_time_, int type_,
         int timeout_, const GlobalInfo &global_info_,
         const std::vector<int> &num_sp_, int worst_sp_cost_,
         const std::vector<Path> &paths,
         const std::vector<Cost<float>> &acc_costs_)
      : id(id_), core_id(-1), arrive_time(arrive_time_),
        next_avai_time(next_avai_time_), finish_time(-1), type(type_ - 1),
        timeout(timeout_), global_info(global_info_), num_sp(num_sp_[type]),
        special_mask(-1), special_cost(worst_sp_cost_ / 2), step(0),
        path(paths[type]), acc_cost(acc_costs_[type]), done(false) {}

  static std::shared_ptr<Packet>
  Read(const std::vector<Path> &paths,
       const std::vector<Cost<float>> &acc_costs_,
       const GlobalInfo &global_info_, const std::vector<int> &num_sp_,
       int worst_sp_cost_, int next_avai_time_, std::istream &in = std::cin) {
    int id_, arrive_time_, type_, timeout_;
    in >> id_ >> arrive_time_ >> type_ >> timeout_;
    return std::make_shared<Packet>(id_, arrive_time_, next_avai_time_, type_,
                                    timeout_, global_info_, num_sp_,
                                    worst_sp_cost_, paths, acc_costs_);
  }

  void exec(int core_id_, int next_avai_time_) {
    core_id = core_id_;
    next_avai_time = next_avai_time_;
    if (path[step] == SPECIAL_NODE_ID) {
      num_sp -= 1;
    }
    step += 1;
    if (step == (int)path.size()) {
      done = true;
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
  float get_slack_time(int cur_time) const {
    int start = std::max(cur_time, next_avai_time);
    float num_cores = global_info.num_cores;
    float eft = start + acc_cost[step] + (float)num_sp * special_cost +
                ((int)path.size() - step) * global_info.c_switch *
                    (num_cores - 1) / num_cores;
    float slack = arrive_time + timeout - eft;
    if (slack < 0) {
      slack = VeryBig - eft;
    }
    return slack;
  }
  float get_priority(int cur_time) const { return -get_slack_time(cur_time); }

  bool can_exec(int cur_time) const {
    if (need_special_task())
      return false;
    return cur_time >= get_next_avai_time();
  }
};
using PckPtr = std::shared_ptr<Packet>;
using WPtr = std::pair<float, PckPtr>;

struct PacketManager {
private:
  std::vector<std::vector<PckPtr>> g_pcks;
  SmallHeap<std::pair<int, PckPtr>> buf_pcks;

public:
  PacketManager() : g_pcks(NUM_OF_NODES), buf_pcks() {}

  std::vector<std::vector<PckPtr>> &get_g_pcks() { return g_pcks; }

  void add(PckPtr ptr) { buf_pcks.push({ptr->get_next_avai_time(), ptr}); }

  void load_pck_buffer(int cur_time) {
    while (!buf_pcks.empty()) {
      auto [ready_time, ptr] = buf_pcks.top();
      if (ready_time > cur_time)
        break;
      buf_pcks.pop();
      g_pcks[ptr->get_next_node_id()].emplace_back(ptr);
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
};

struct Scheduler {
  PacketManager pck_manager;
  int finish_num;
  int c_switch;
  const std::vector<Cost<int>> &costs;
  Cost<int> special_costs_result;
  SmallHeap<std::pair<int, PckPtr>> &query_events;

  Scheduler(int c_switch_, const std::vector<Cost<int>> &costs_,
            const Cost<int> &special_costs_,
            SmallHeap<std::pair<int, PckPtr>> &query_events_)
      : pck_manager(), finish_num(0), c_switch(c_switch_), costs(costs_),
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

  void add(PckPtr pck) { pck_manager.add(pck); }

  bool can_exec(int cur_time) { return pck_manager.can_exec(cur_time); }

  std::pair<int, std::vector<PckPtr>> choose_to_exec(int cur_time,
                                                     int second_time) {
    float next_core_time = std::max(second_time, cur_time);
    bool single = false;
    auto &g_pcks = pck_manager.get_g_pcks();

    auto sort_pcks = [&]() {
      for (auto &ptrs : g_pcks)
        std::sort(ptrs.begin(), ptrs.end(),
                  [&](const auto &lhs, const auto &rhs) {
                    return lhs->get_slack_time(cur_time) <
                           rhs->get_slack_time(cur_time);
                  });
    };

    auto batched_naive = [&]() {
      std::vector<std::vector<PckPtr>> poped(NUM_OF_NODES);

      auto dump = [&](int nid) {
        int max_batch = costs[nid].size();
        auto &tar_pcks = g_pcks[nid];
        for (int i = 0; i < max_batch; i++) {
          if (tar_pcks.empty())
            break;
          poped[nid].emplace_back(tar_pcks.back());
          tar_pcks.pop_back();
        }
      };

      auto redump = [&](int nid, int batch) {
        for (int i = 0; i < NUM_OF_NODES; i++) {
          if (i != nid) {
            for (auto ptr : poped[i]) {
              g_pcks[i].emplace_back(ptr);
            }
          } else {
            while (poped[i].size() > batch) {
              g_pcks[i].emplace_back(poped[i].back());
              poped[i].pop_back();
            }
          }
        }
      };

      auto compute_score = [&](int this_nid, int batch) -> float {
        float basic_cost = costs[this_nid][batch - 1];
        float this_cost_0 = costs[this_nid][0];

        auto compute_this_node = [&](int other_nid) -> int {
          int num_tle = 0;
          int num_poped = poped[other_nid].size();
          for (int i = 0; i < num_poped; i++) {
            auto ptr = poped[other_nid][i];

            if (other_nid == this_nid && i < batch) {
              float rt = ptr->get_slack_time(cur_time);
              float ex_cost = basic_cost - this_cost_0;
              if (is_timeout(rt - ex_cost))
                num_tle += 1;
            } else {
              float rt = ptr->get_slack_time(
                  std::min(cur_time + basic_cost, next_core_time));
              if (is_timeout(rt))
                num_tle += 1;
            }
          }
          return num_tle;
        };

        int num_tle = 0;
        if (single) {
          num_tle += compute_this_node(this_nid);
        } else {
          for (int nid = 0; nid < NUM_OF_NODES; nid++) {
            num_tle += compute_this_node(nid);
          }
        }
        float score = -num_tle;
        return score;
      };
      // Dump
      for (int nid = 0; nid < NUM_OF_NODES; nid++) {
        dump(nid);
      }

      int pre_best_nid = -1;
      float pre_best_prio;
      if (single) {
        for (int nid = 0; nid < NUM_OF_NODES; nid++) {
          if (poped[nid].empty())
            continue;
          float mx_prio = INF;
          for (const auto &ptr : poped[nid]) {
            if (mx_prio >= INF - 1 || ptr->get_priority(cur_time) > mx_prio) {
              mx_prio = ptr->get_priority(cur_time);
            }
          }
          if (pre_best_nid == -1 || mx_prio > pre_best_prio) {
            pre_best_nid = nid;
            pre_best_prio = mx_prio;
          }
        }
      }

      // Choose max score
      int best_nid = -1, best_batch = -1;
      float best_score = 0, best_prio;
      for (int nid = 0; nid < NUM_OF_NODES; nid++) {
        if (single) {
          if (nid != pre_best_nid)
            continue;
        }
        int num_poped = poped[nid].size();
        float prio = num_poped > 0 ? poped[nid][0]->get_priority(cur_time) : 0;
        for (int batch = 1; batch <= num_poped; batch++) {
          float score = compute_score(nid, batch);
          if (best_nid == -1 || score > best_score ||
              (score == best_score && batch > best_batch) ||
              (score == best_score && batch == best_batch &&
               prio > best_prio)) {
            best_nid = nid;
            best_batch = batch;
            best_score = score;
            best_prio = prio;
          }
        }
      }

      // Redump
      redump(best_nid, best_batch);
      std::vector<PckPtr> exec_ptrs;
      for (auto ptr : poped[best_nid])
        exec_ptrs.emplace_back(ptr);
      return std::make_pair(best_nid, exec_ptrs);
    };

    sort_pcks();
    pck_manager.load_pck_buffer(cur_time);
    return batched_naive();
  }

  void exec(const std::vector<PckPtr> &ptrs, int core_id, int next_avai_time) {
    auto exec_once = [&](PckPtr ptr) {
      ptr->exec(core_id, next_avai_time);
      if (ptr->need_special_task()) {
        query_events.push({next_avai_time, ptr});
      } else {
        if (ptr->is_finish()) {
          finish_num += 1;
        } else {
          pck_manager.add(ptr);
        }
      }
    };

    for (auto ptr : ptrs) {
      exec_once(ptr);
    }
  }

  int eval_overhead(int core_id, int node_id,
                    const std::vector<PckPtr> &ptrs) const {
    int batch = ptrs.size();
    int core_overhead = costs[node_id][batch - 1];
    int overhead = core_overhead;
    for (auto ptr : ptrs) {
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

  void deal_query(PckPtr ptr, int special_mask) {
    ptr->update_mask(special_mask, special_costs_result[special_mask]);
    pck_manager.add(ptr);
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
  GlobalInfo gloal_info;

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
    gloal_info.num_cores = num_cores;
    gloal_info.c_switch = c_switch;
  };

  auto solve_subtask = [&]() {
    int num_packets = 0;
    std::cin >> num_packets;

    // Perf Counter
    int num_exec = 0;
    int num_event = 0;

    // Machine Runtime Info
    SmallHeap<int> recv_events, exec_events, finish_events;
    SmallHeap<std::pair<int, PckPtr>> query_events;
    CoreManager core_manager(num_cores);
    Scheduler scheduler(c_switch, costs, special_costs, query_events);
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
      auto [query_et, _] = query_events.empty() ? std::make_pair(INF, nullptr)
                                                : query_events.top();
      int finish_et = finish_events.empty() ? INF : finish_events.top();
      recv_et = std::max(recv_et, last_time + 1);
      exec_et = std::max(exec_et, last_time + 1);
      query_et = std::max(query_et, last_time + 1);
      finish_et = std::max(finish_et, last_time + 1);

      // Try Finish
      if (scheduler.get_finish_num() == num_packets) {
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

        if (scheduler.can_exec(exec_et)) {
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
        auto ptr = Packet::Read(paths, acc_costs, gloal_info, num_sp,
                                worst_sp_cost, cur_time + c_r);
        scheduler.add(ptr);
      }
      recv_manager.recv(cur_time);
      // err_s << "success, next_avai: " << last_recv_time << std::endl;
      return false;
    };

    // Exec
    auto do_exec = [&](int cur_time) -> bool {
      /// TODO: workaround
      auto [core_id, second_time] = core_manager.choose_to_exec(cur_time);
      auto [node_id, exec_ptrs] =
          scheduler.choose_to_exec(cur_time, second_time);
      int batch = exec_ptrs.size();

      PERF_batch_full += batch;
      // std::cerr << "E cur_time=" << cur_time << " core_id=" << core_id + 1
      //           << " node_id=" << node_id + 1 << " batch=" << batch;
      out_s << "E " << cur_time << ' ' << core_id + 1 << ' ' << node_id + 1
            << ' ' << batch;
      for (auto id : exec_ptrs) {
        // std::cerr << " id=" << id->get_id();
        out_s << ' ' << id->get_id();
      }
      // std::cerr << std::endl;
      out_s << std::endl;

      int overhead = scheduler.eval_overhead(core_id, node_id, exec_ptrs);
      int next_avai_time = cur_time + overhead;
      scheduler.exec(exec_ptrs, core_id, next_avai_time);
      core_manager.exec(core_id, next_avai_time);

      // update events
      recv_events.push(next_avai_time - c_r);
      exec_events.push(next_avai_time);

      return false;
    };

    // Query
    auto do_query = [&](int cur_time) -> bool {
      // Pop event queue
      auto [_, ptr] = query_events.empty() ? std::make_pair(INF, nullptr)
                                           : query_events.top();
      query_events.pop();

      out_s << "Q " << cur_time << ' ' << ptr->get_id() << std::endl;
      // err_s << "Q " << cur_time << " packet_id=" << packet_id << std::endl;
      int bitmap;
      std::cin >> bitmap;

      scheduler.deal_query(ptr, bitmap);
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
