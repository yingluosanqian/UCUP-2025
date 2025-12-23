/*
 * too big batch cause much more timeout!!!
 */

#include <algorithm>
#include <array>
#include <bits/stdc++.h>
#include <cassert>
#include <iostream>
#include <ostream>
#include <unordered_map>
#include <vector>

template <typename T> using Vec = std::vector<T>;
using Path = std::vector<int>;
template <int N> using Graph = std::array<std::array<int, N>, N>;
template <typename T> using Cost = Vec<T>;
template <typename T> using BigHeap = std::priority_queue<T>;
template <typename T>
using SmallHeap = std::priority_queue<T, Vec<T>, std::greater<T>>;

float perf_recv_count = 0;
float perf_exec_count = 0;
float perf_exec_batch = 0;
float perf_exec_max_batch = 0;
float perf_num_switch = 0;
float perf_num_switch_rate = 0;
float perf_cid_hit = 0;
float perf_min_slack_avg = 0;
float perf_fail_max_batch = 0;
float perf_avg_avail_cores = 0;
float perf_core_delay_time = 0;
float perf_core_usg = 0;

constexpr int NUM_OF_PACKET_TYPE = 7;
constexpr int NUM_OF_NODES = 20;
constexpr int NUM_OF_SPECIAL_TASK = 8;
constexpr int SPECIAL_NODE_ID = 7;
constexpr int VeryBig = (int)5e8;
constexpr int TimeOutLine = (int)2e8;
constexpr int INF = (int)1e9;

bool is_timeout(float rt) { return rt < 0 || rt > TimeOutLine; }

enum ACTION : int { Exec = 0, Recv = 1, Query = 2, Finish = 3, SKIP = 4 };

float rel_diff(float a, float b) {
  return fabs(a - b) / std::max(fabs(a), fabs(b));
}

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

  std::pair<Vec<int>, int> list_cores(int cur_time) {
    Vec<int> free_cores;
    int est = INF;
    for (int i = 0; i < num_cores; i++) {
      if (cores[i].earlist_free_time <= cur_time) {
        free_cores.emplace_back(i);
      } else {
        est = std::min(est, cores[i].earlist_free_time);
      }
    }
    if (free_cores.size() > 1) {
      est = cur_time;
    }
    return {free_cores, est};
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
        special_mask(-1), special_cost(0), step(0), path(paths[type]),
        acc_cost(acc_costs_[type]), done(false) {}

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
  int get_timeout() const { return timeout; }
  int get_special_mask() const { return special_mask; }
  int get_special_cost() const { return special_cost; }
  int get_next_node_id() const { return path.at(step); }
  int get_next_avai_time() const { return next_avai_time; }
  float get_eft(int cur_time) const {
    int start = std::max(cur_time, next_avai_time);
    float eft = start + acc_cost[step] + (float)num_sp * special_cost;
    // ((int)path.size() - step) * global_info.c_switch * (num_cores - 1) /
    // num_cores;
    return eft;
  }
  float get_slack_time(int cur_time) const {
    float eft = get_eft(cur_time);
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
  int tot_num;
  int c_switch;
  const std::vector<Cost<int>> &costs;
  Cost<int> special_costs_result;
  SmallHeap<std::pair<int, PckPtr>> &query_events;
  const Graph<NUM_OF_NODES> &graph;
  float select_batch_diff_tol;

  Scheduler(int tot_num_, int c_switch_, const std::vector<Cost<int>> &costs_,
            const Cost<int> &special_costs_,
            SmallHeap<std::pair<int, PckPtr>> &query_events_,
            const Graph<NUM_OF_NODES> &graph_)
      : pck_manager(), finish_num(0), tot_num(tot_num_), c_switch(c_switch_),
        costs(costs_), query_events(query_events_), graph(graph_) {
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

    select_batch_diff_tol = 0;
  }

  void add(PckPtr pck) { pck_manager.add(pck); }

  bool can_exec(int cur_time) { return pck_manager.can_exec(cur_time); }

  std::tuple<int, int, std::vector<PckPtr>>
  choose_to_exec(int cur_time, Vec<int> cores, int second_time,
                 const std::vector<Core> &all_cores) {
    using CoreInfo = std::array<std::pair<int, int>, NUM_OF_NODES>;
    using SlackInfo = std::array<float, NUM_OF_NODES>;

    perf_avg_avail_cores += cores.size();
    int unexec_delay = std::max(second_time, cur_time + 1) - cur_time;
    auto &g_pcks = pck_manager.get_g_pcks();
    auto analysis = [&]() {
      CoreInfo core_info;
      SlackInfo slack_info;
      for (int nid = 0; nid < (int)NUM_OF_NODES; nid++) {
        std::unordered_map<int, int> cnt;
        const auto &ptrs = g_pcks[nid];
        if (ptrs.empty()) {
          slack_info[nid] = INF;
          continue;
        }

        PckPtr min_p;
        float slack = INF;
        for (const auto &ptr : ptrs) {
          cnt[ptr->get_core_id()] += 1;
          float slack_i = ptr->get_slack_time(cur_time);
          if (slack_i < slack) {
            slack = slack_i;
            min_p = ptr;
          }
        }
        slack_info[nid] = slack;

        int num_neg_1 = cnt[-1];
        int first = true;
        for (auto cid : cores) {
          int num = cnt[cid] + num_neg_1;
          if (first || num > core_info[nid].second ||
              (num == core_info[nid].second && min_p->get_core_id())) {
            first = false;
            core_info[nid] = {cid, num};
          }
        }
      }
      return std::make_tuple(core_info, slack_info);
    };

    auto select_nid = [&](const CoreInfo &core_info,
                          const SlackInfo &slack_info) {
      /// Workaround
      auto best_nid = std::min_element(slack_info.begin(), slack_info.end()) -
                      slack_info.begin();
      auto min_slack = slack_info.at(best_nid);
      for (int nid = 0; nid < NUM_OF_NODES; nid++) {
        if (g_pcks[nid].empty())
          continue;
        // if (min_slack >= 5000 || rel_diff(slack_info[nid], min_slack) <=
        // 0.05) {
        if (rel_diff(slack_info[nid], min_slack) <= 0.05) {
          if (core_info[nid].second > core_info[best_nid].second) {
            best_nid = nid;
          }
        }
      }
      if (!is_timeout(min_slack))
        perf_min_slack_avg += min_slack;
      std::sort(g_pcks[best_nid].begin(), g_pcks[best_nid].end(),
                [&](const auto &lhs, const auto &rhs) {
                  // Slack
                  auto lhs_slack = lhs->get_slack_time(cur_time);
                  auto rhs_slack = rhs->get_slack_time(cur_time);
                  if (lhs_slack != rhs_slack)
                    return lhs_slack < rhs_slack;
                  // EFT
                  auto lhs_eft = lhs->get_eft(cur_time);
                  auto rhs_eft = rhs->get_eft(cur_time);
                  if (lhs_eft != rhs_eft)
                    return lhs_eft > rhs_eft;
                  // Timeout
                  auto lhs_timeout = lhs->get_timeout();
                  auto rhs_timeout = rhs->get_timeout();
                  if (lhs_timeout != rhs_timeout)
                    return lhs_timeout < rhs_timeout;
                  // Event Id
                  return lhs->get_id() < rhs->get_id();
                });
      return std::make_tuple(best_nid, core_info[best_nid].first);
    };

    auto tot_active = [&]() {
      int sum = 0;
      for (int i = 0; i < NUM_OF_NODES; i++) {
        sum += g_pcks[i].size();
      }
      return sum;
    };

    auto select_batch = [&](int nid, int cid) {
      // Analysis
      auto &ptrs = g_pcks[nid];
      auto &cost = costs[nid];
      int max_batch = std::min(cost.size(), ptrs.size());
      float slack_0_origin = ptrs[0]->get_slack_time(cur_time);

      // Count same core
      int num_no_switch = 0;
      for (const auto &ptr : ptrs) {
        int ptr_cid = ptr->get_core_id();
        if (ptr_cid == -1 || ptr_cid == cid)
          num_no_switch += 1;
      }

      int best_batch = -1;
      float least_eff = INF;
      float sp_value = 0.0f;
      /// FIX:
      float tot = tot_active();
      // float num_avai_cores = std::max(1, (int)cores.size() - 1);
      float num_avai_cores = std::max(1, (int)cores.size());
      // float num_avai_cores = 1;
      int batch_ub = std::max(1, (int)std::ceil(tot / num_avai_cores));
      batch_ub = std::max(1, batch_ub);
      batch_ub = std::min(max_batch, batch_ub);

      // Update tol
      if (perf_core_delay_time / perf_exec_count >= 1) {
        select_batch_diff_tol /= 1.5;
      } else {
        select_batch_diff_tol += 0.01;
      }
      select_batch_diff_tol = 0;

      for (int batch = 1; batch <= batch_ub; batch++) {
        float eff;
        eff = (float)cost[batch - 1];
        eff += std::max(0, batch - num_no_switch) * c_switch;
        if (nid == SPECIAL_NODE_ID) {
          sp_value += ptrs[batch - 1]->get_special_cost();
          eff += sp_value;
        }
        eff /= batch;
        if (best_batch == -1 || eff < least_eff ||
            rel_diff(eff, least_eff) <= select_batch_diff_tol) {
          best_batch = batch;
          least_eff = eff;
        }
        // std::cerr << "> eff=" << eff << std::endl;
      }

      // std::cerr << "> best eff=" << least_eff << std::endl;
      return best_batch;
    };

    auto batched_opt = [&]() {
      pck_manager.load_pck_buffer(cur_time);
      auto [core_info, slack_info] = analysis();
      auto [nid, cid] = select_nid(core_info, slack_info);
      auto batch_size = select_batch(nid, cid);
      // Swap trick
      std::vector<PckPtr> exec_ptrs;
      auto &ptrs = g_pcks[nid];

      int len = ptrs.size();
      constexpr int QueLevel = 4;
      std::queue<int> que[QueLevel], keep;
      std::set<int> ids;
      for (int i = 0; i < len; i++) {
        if (i == 0) {
          ids.insert(i);
        } else if (ptrs[i]->get_core_id() == cid) {
          que[0].push(i);
        } else if (ptrs[i]->get_core_id() == -1) {
          que[1].push(i);
        } else if (ptrs[i]->type == ptrs[0]->type) {
          que[2].push(i);
        } else {
          que[3].push(i);
        }
      }
      for (int lv = 0; lv < QueLevel; lv++) {
        auto &q = que[lv];
        while (ids.size() < batch_size && !q.empty()) {
          auto id = q.front();
          ids.insert(id);
          q.pop();
        }
      }

      std::vector<PckPtr> left;
      for (int i = 0; i < len; i++) {
        if (!ids.empty() && *ids.begin() == i) {
          exec_ptrs.emplace_back(ptrs[i]);
          ids.erase(ids.begin());
        } else {
          left.emplace_back(ptrs[i]);
        }
      }
      std::swap(ptrs, left);
      perf_exec_count += 1;
      perf_exec_batch += exec_ptrs.size();
      perf_exec_max_batch += exec_ptrs.size() + g_pcks[nid].size();
      return std::tuple(cid, nid, exec_ptrs);
    };
    return batched_opt();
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

    int num_switch = 0;
    for (auto ptr : ptrs) {
      if (ptr->get_core_id() != core_id) {
        num_switch += 1;
      }
      if (node_id == SPECIAL_NODE_ID) {
        overhead += ptr->get_special_cost();
      }
    }
    overhead += num_switch * c_switch;
    perf_num_switch += num_switch;
    perf_num_switch_rate += (float)num_switch / ptrs.size();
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
  Graph<NUM_OF_NODES> graph{};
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
    // Clear Graph
    for (int i = 0; i < NUM_OF_NODES; i++)
      for (int j = 0; j < NUM_OF_NODES; j++)
        graph[i][j] = 0;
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
      for (int i = 0; i < len; i++) {
        for (int j = i + 1; j < len; j++) {
          graph[path[i]][path[j]] += 1;
        }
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

    // Machine Runtime Info
    SmallHeap<int> recv_events, exec_events, finish_events;
    SmallHeap<std::pair<int, PckPtr>> query_events;
    CoreManager core_manager(num_cores);
    Scheduler scheduler(num_packets, c_switch, costs, special_costs,
                        query_events, graph);
    RecvManager recv_manager(c_r);

    auto initialize_events = [&]() { recv_events.push(1); };

    // Recv
    auto do_recv = [&](int cur_time) {
      // std::cerr << "time=" << cur_time << " Try Recv" << std::endl;
      if (recv_events.empty())
        return;
      if (recv_events.top() > cur_time)
        return;
      do {
        recv_events.pop();
      } while (!recv_events.empty() && recv_events.top() <= cur_time);
      if (!recv_manager.cound_recv(cur_time))
        return;

      // std::cerr << "time=" << cur_time << " Recv" << std::endl;
      perf_recv_count += 1;
      out_s << "R " << cur_time << std::endl;
      // err_s << "R " << cur_time << std::endl;
      int p;
      std::cin >> p;
      if (p > 0) {
        for (int i = 0; i < p; i++) {
          auto ptr = Packet::Read(paths, acc_costs, gloal_info, num_sp,
                                  worst_sp_cost, cur_time + c_r);
          scheduler.add(ptr);
        }
      } else {
        recv_events.push(cur_time + c_r);
      }
      recv_manager.recv(cur_time);
    };

    // Query
    auto do_query = [&](int cur_time) {
      // std::cerr << "time=" << cur_time << " Try Query" << std::endl;
      while (!query_events.empty()) {
        auto [t, ptr] = query_events.top();
        if (t == cur_time) {
          query_events.pop();
          // std::cerr << "time=" << cur_time << " Query" << std::endl;
          out_s << "Q " << cur_time << ' ' << ptr->get_id() << std::endl;
          int bitmap;
          std::cin >> bitmap;
          scheduler.deal_query(ptr, bitmap);
        } else {
          break;
        }
      }
    };

    // Exec
    auto do_exec = [&](int cur_time) {
      /// TODO: workaround
      while (scheduler.can_exec(cur_time)) {
        auto [cores, second_time] = core_manager.list_cores(cur_time);
        if (cores.size() == 0)
          break;
        auto [core_id, node_id, exec_ptrs] = scheduler.choose_to_exec(
            cur_time, cores, second_time, core_manager.cores);
        int batch = exec_ptrs.size();
        // std::cerr << "time=" << cur_time << " Exec" << std::endl;
        // std::cerr << "E cur_time=" << cur_time << " core_id=" << core_id + 1
        //           << " node_id=" << node_id + 1 << " batch=" << batch;
        out_s << "E " << cur_time << ' ' << core_id + 1 << ' ' << node_id + 1
              << ' ' << batch;
        for (auto id : exec_ptrs) {
          // std::cerr << " id=" << id->get_id();
          out_s << ' ' << id->get_id();
        }
        out_s << std::endl;

        float delay_time =
            cur_time - core_manager.cores[core_id].earlist_free_time;
        // std::cerr << "delay=" << delay_time << std::endl;
        perf_core_delay_time += delay_time;

        int overhead = scheduler.eval_overhead(core_id, node_id, exec_ptrs);
        int next_avai_time = cur_time + overhead;
        scheduler.exec(exec_ptrs, core_id, next_avai_time);
        core_manager.exec(core_id, next_avai_time);
        // std::cerr << "NextAvai:" << next_avai_time << std::endl;
        perf_core_usg += overhead;

        // update events
        recv_events.push(next_avai_time - c_r);
      }
    };

    // Finish
    auto do_finish = [&](int cur_time) -> bool {
      if (scheduler.get_finish_num() == num_packets) {
        out_s << "F" << std::endl;
        return true;
      }
      return false;
    };

    // Initialize
    initialize_events();
    int cur_time = 0;
    while (true) {
      cur_time += 1;
      do_recv(cur_time);
      do_query(cur_time);
      do_exec(cur_time);
      if (do_finish(cur_time))
        break;
    }
    return cur_time;
  };

  // Solve
  auto solve = [&]() {
    // Read Info
    read_info();

    // Solve Subtask
    for (int i = 0; i < 5; i++) {
      perf_exec_count = 0;
      perf_exec_batch = 0;
      perf_exec_max_batch = 0;
      perf_num_switch = 0;
      perf_num_switch_rate = 0;
      perf_cid_hit = 0;
      perf_min_slack_avg = 0;
      perf_fail_max_batch = 0;
      perf_avg_avail_cores = 0;
      perf_recv_count = 0;
      perf_core_delay_time = 0;

      float finish_time = solve_subtask();
      std::cerr << "Subtask " << i << std::endl;
      std::cerr << "perf_recv_count=" << perf_recv_count << std::endl;
      std::cerr << "exec_count=" << perf_exec_count << std::endl;
      std::cerr << "avg_batch=" << perf_exec_batch / perf_exec_count
                << std::endl;
      std::cerr << "all_batch=" << perf_exec_max_batch / perf_exec_count
                << std::endl;
      std::cerr << "all_switch=" << perf_num_switch << std::endl;
      std::cerr << "avg_switch_rate=" << perf_num_switch_rate / perf_exec_count
                << std::endl;
      std::cerr << "avg_min_salck=" << perf_min_slack_avg / perf_exec_count
                << std::endl;
      std::cerr << "fail_max_batch_rate="
                << perf_fail_max_batch / perf_exec_count << std::endl;
      std::cerr << "perf_avg_avail_cores="
                << perf_avg_avail_cores / perf_exec_count << std::endl;
      std::cerr << "perf_avg_core_delay_time="
                << perf_core_delay_time / perf_exec_count << std::endl;
      std::cerr << "finish time=" << finish_time << std::endl;
      std::cerr << std::endl;
    }
  };

  // Run solver
  solve();

  return 0;
}
