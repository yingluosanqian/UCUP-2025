/*
 * will node 8 be the first node on an execution path
 * be careful to assign task to core 0
 * faster special cost computation
 */

#include <iostream>
#include <memory>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using Path = std::vector<int>;
using Cost = std::vector<int>;

constexpr int NUM_OF_packet_TYPE = 7;
constexpr int NUM_OF_NODES = 20;
constexpr int NUM_OF_SPECIAL_TASK = 8;
constexpr int SPECIAL_NODE_ID = 7;

enum ACTION : int { Recv = 0, Exec = 1, Query = 2, Finish = 3, SKIP = 4 };

// Removable Heap
template <typename T, typename Cmp> struct Set {
  std::priority_queue<T, std::vector<T>, Cmp> a, b;

  void push(T t) { a.emplace(t); }

  void erase(T t) { b.emplace(t); }

  T top() {
    while (!b.empty() && a.top() == b.top()) {
      a.pop();
      b.pop();
    }
    return a.top();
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
  const Cost &cost;
  Core() = delete;
  Core(const Cost &cost_) : earlist_free_time(1), cost(cost_) {}

  void exec(int next_avai_time_) { earlist_free_time = next_avai_time_; }
};

struct CoreManager {
  int num_cores;
  std::vector<Core> cores;

  CoreManager() = delete;
  CoreManager(int num_cores_, const std::vector<Cost> &costs_)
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

  int get_eft(int core_id) { return cores[core_id].earlist_free_time; }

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
  bool done;

  Packet() = delete;
  Packet(int id_, int arrive_time_, int type_, int timeout_,
         const std::vector<Path> &paths)
      : id(id_), core_id(-1), arrive_time(arrive_time_), next_avai_time(0),
        finish_time(-1), type(type_ - 1), timeout(timeout_), special_mask(-1),
        step(0), path(paths[type]), done(false) {}

  static std::shared_ptr<Packet> Read(const std::vector<Path> &paths,
                                      std::istream &in = std::cin) {
    int id, arrive_time, type, timeout;
    in >> id >> arrive_time >> type >> timeout;
    return std::make_shared<Packet>(id, arrive_time, type, timeout, paths);
  }

  void exec(int core_id_, int next_avai_time_) {
    core_id = core_id_;
    next_avai_time = next_avai_time_;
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

  bool can_exec(int cur_time) const {
    if (need_special_task())
      return false;
    // std::cerr << "[Pass] id=" << id << std::endl;
    return cur_time >= get_next_avai_time();
  }

  bool operator<(const Packet &other) const {
    return next_avai_time > other.next_avai_time;
  }
};

struct PacketComparator {
  bool operator()(const std::shared_ptr<Packet> &a,
                  const std::shared_ptr<Packet> &b) const {
    return *a < *b;
  }
};

struct PacketManager {
  std::unordered_map<int, std::shared_ptr<Packet>> packets;
  std::unordered_set<int> need_special_packets_id;
  int finish_num;
  int c_switch;
  Cost special_costs_result;
  const std::vector<Cost> &costs;
  Set<std::shared_ptr<Packet>, PacketComparator> ordered_packets;

  PacketManager(int c_switch_, const std::vector<Cost> &costs_,
                const Cost &special_costs_)
      : packets({}), finish_num(0), c_switch(c_switch_), costs(costs_) {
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
    ordered_packets.push(packet);
  }

  void exec(const std::vector<int> &packet_ids, int core_id,
            int next_avai_time) {
    auto exec_once = [&](int id) {
      auto &packet_ptr = packets[id];
      // std::cerr << "[exec] id=" << id << std::endl;
      packet_ptr->exec(core_id, next_avai_time);
      if (packet_ptr->need_special_task()) {
        // std::cerr << "[Insert]" << std::endl;
        need_special_packets_id.insert(id);
        ordered_packets.erase(packet_ptr);
      }
      if (packet_ptr->finish()) {
        packets.erase(id);
        ordered_packets.erase(packet_ptr);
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
      if (ptr->get_core_id() != -1 && ptr->get_core_id() != core_id) {
        overhead += c_switch;
      }
      if (node_id == SPECIAL_NODE_ID) {
        overhead += ptr->get_special_cost();
      }
    }
    return overhead;
  }

  bool can_exec(int cur_time) {
    /// TODO: workaround
    if (ordered_packets.empty()) {
      return false;
    }
    auto x = ordered_packets.top();
    auto debug_packets = ordered_packets;
    while (!debug_packets.empty()) {
      auto tp = debug_packets.top();
      std::cerr << "id=" << tp->id << " time=" << tp->get_next_avai_time() << std::endl;
      debug_packets.erase(tp);
    }
    if (x->can_exec(cur_time))
      return true;
    // for (auto &[_, ptr] : packets) {
    //   if (ptr->can_exec(cur_time)) {
    //     return true;
    //   }
    // }
    return false;
  }

  std::pair<int, std::vector<int>> choose_to_exec(int cur_time, int max_batch) {
    /// TODO: workaround

    for (auto &[id, ptr] : packets) {
      if (ptr->can_exec(cur_time)) {
        int node_id = ptr->get_next_node_id();
        std::vector<int> ids{id};
        std::cerr << "> avai_id=" << id << " time=" << ptr->get_next_avai_time()
                  << std::endl;
        break;
      }
    }
    auto x = ordered_packets.top();
    if (x->can_exec(cur_time)) {
      int node_id = x->get_next_node_id();
      std::vector<int> ids{x->get_id()};
      std::cerr << "fast_id=" << x->get_id()
                << " time=" << x->get_next_avai_time() << std::endl;
      return std::make_pair(node_id, ids);
    }
    std::cerr << "Failed" << std::endl;
    // for (auto &[id, ptr] : packets) {
    //   if (ptr->can_exec(cur_time)) {
    //     int node_id = ptr->get_next_node_id();
    //     std::vector<int> ids{id};
    //     return std::make_pair(node_id, ids);
    //   }
    // }
    return {-1, {}};
  }

  void update_mask(int packet_id, int special_mask) {
    auto &packet_ptr = packets[packet_id];
    packet_ptr->update_mask(special_mask, special_costs_result[special_mask]);
    // std::cerr << "[Erase]"
    //           << " packet_id=" << packet_id << std::endl;
    need_special_packets_id.erase(packet_id);
    ordered_packets.push(packet_ptr);
  }

  int get_finish_num() const { return finish_num; }

  int get_need_special_id(int cur_time) const {
    if (need_special_packets_id.empty())
      return -1;
    else {
      int id = *need_special_packets_id.begin();
      if (cur_time >= packets.at(id)->get_next_avai_time())
        return *need_special_packets_id.begin();
      else
        return -1;
    }
  }
};

// Main
int main() {
  // auto& out_s = std::cout;
  auto &out_s = std::cout;
  // auto &err_s = std::cerr;

  // Problem Config
  std::vector<Path> paths(NUM_OF_packet_TYPE);
  std::vector<Cost> costs(NUM_OF_NODES);
  Cost special_costs(NUM_OF_SPECIAL_TASK);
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
    for (auto &cost : costs) {
      int batch;
      std::cin >> batch;
      cost.resize(batch);
      for (auto &value : cost) {
        std::cin >> value;
      }
    }

    // Special Cost
    for (auto &cost : special_costs) {
      std::cin >> cost;
    }

    // Machine Info
    std::cin >> num_cores >> c_switch >> c_r;
  };

  auto solve_subtask = [&]() {
    int num_packets = 0;
    std::cin >> num_packets;
    int last_recv_time = 0;
    int cur_time = 0;

    // Machine Runtime Info
    CoreManager core_manager(num_cores, costs);
    PacketManager packet_manager(c_switch, costs, special_costs);

    // Choose Current Action
    auto choose_cur_action = [&]() -> ACTION {
      auto can_recv = [&]() -> bool {
        // std::cerr << "cur_time: " << cur_time << std::endl;
        // std::cerr << "eft: " << core_manager.get_eft(0) << std::endl;
        if (last_recv_time > 0 && cur_time < last_recv_time + c_r)
          return false;
        if (cur_time < core_manager.get_eft(0))
          return false;
        return true;
      };
      auto can_exec = [&]() -> bool {
        if (packet_manager.can_exec(cur_time) &&
            core_manager.has_empty_core(cur_time))
          return true;
        return false;
      };

      if (packet_manager.get_need_special_id(cur_time) != -1) {
        return ACTION::Query;
      }
      if (packet_manager.get_finish_num() == num_packets) {
        return ACTION::Finish;
      }

      bool could_recv = can_recv();
      bool could_exec = can_exec();
      if (false == could_recv && true == could_exec) {
        return ACTION::Exec;
      } else if (false == could_exec && true == could_recv) {
        return ACTION::Recv;
      } else if (true == could_exec && true == could_recv) {
        static ACTION action = ACTION::Exec;
        if (action == ACTION::Exec) {
          action = ACTION::Recv;
        } else {
          action = ACTION::Exec;
        }
        return action;
      }

      return ACTION::SKIP;
    };

    // Recv
    auto do_recv = [&]() -> bool {
      out_s << "R " << cur_time << std::endl;
      // err_s << "R " << cur_time << std::endl;
      int p;
      std::cin >> p;
      for (int i = 0; i < p; i++) {
        auto ptr = Packet::Read(paths);
        packet_manager.add(ptr);
      }
      last_recv_time = cur_time + c_r;
      // err_s << "success, next_avai: " << last_recv_time << std::endl;
      return false;
    };

    // Exec
    auto do_exec = [&]() -> bool {
      /// TODO: workaround
      auto [core_id, max_batch] = core_manager.choose_to_exec(cur_time);
      auto [node_id, exec_id] =
          packet_manager.choose_to_exec(cur_time, max_batch);
      int batch = exec_id.size();

      out_s << "E " << cur_time << ' ' << core_id + 1 << ' ' << node_id + 1
            << ' ' << batch;
      // err_s << "E cur_time=" << cur_time << " core_id=" << core_id + 1
      //       << " node_id=" << node_id + 1 << " batch=" << batch;
      for (auto id : exec_id) {
        out_s << ' ' << id;
        // err_s << " id=" << id;
      }
      out_s << std::endl;
      // err_s << std::endl;

      int overhead = packet_manager.eval_overhead(core_id, node_id, exec_id);
      int next_avai_time = cur_time + overhead;
      packet_manager.exec(exec_id, core_id, next_avai_time);
      core_manager.exec(core_id, next_avai_time);
      // err_s << "next_avai_time=" << next_avai_time << std::endl;

      return false;
    };

    // Query
    auto do_query = [&]() -> bool {
      int packet_id = packet_manager.get_need_special_id(cur_time);

      out_s << "Q " << cur_time << ' ' << packet_id << std::endl;
      // err_s << "Q " << cur_time << " packet_id=" << packet_id << std::endl;
      int bitmap;
      std::cin >> bitmap;

      packet_manager.update_mask(packet_id, bitmap);
      return false;
    };

    // Finish
    auto do_finish = [&]() -> bool {
      out_s << "F" << std::endl;
      return true;
    };

    // dispatch
    auto dispatch = [&](auto action) -> bool {
      if (action == ACTION::Recv) {
        return do_recv();
      } else if (action == ACTION::Exec) {
        return do_exec();
      } else if (action == ACTION::Query) {
        return do_query();
      } else if (action == ACTION::Finish) {
        return do_finish();
      } else if (action == ACTION::SKIP) {
        return false;
      }
      return true;
    };

    int time_step = 1;
    while (true) {
      cur_time += time_step;
      auto action = choose_cur_action();
      // std::cerr << "time: " << cur_time << " action: " << action <<
      // std::endl;
      if (action == ACTION::SKIP) {
        time_step *= 2;
      } else {
        time_step = 1;
      }
      auto done = dispatch(action);

      if (done)
        break;
    };
  };

  // Solve
  auto solve = [&]() {
    // Read Info
    read_info();

    // Solve Subtask
    for (int i = 0; i < 5; i++) {
      solve_subtask();
    }
  };

  // Run solver
  solve();

  return 0;
}
