// simulator.hpp - UCB-Trie vs popularity on identical simulated traffic.
#pragma once
#include <array>
#include <cstddef>
#include <string>
#include "ucb_trie.hpp"

namespace ucb {

struct SimResult {
    std::string name;
    double hit_at_k = 0, mrr = 0, short_hit = 0, hit_before = 0, hit_after = 0;
    long recovery = -1;          // queries after the shift; -1 = not recovered
    double us_per_query = 0;
    std::size_t records = 0, bytes = 0;
};

std::array<SimResult, 4> run_simulation(const Config &base, int n_queries, int drift_at);
void print_simulation(const Config &base, int n_queries, int drift_at,
                      const std::array<SimResult, 4> &r);

}  // namespace ucb
