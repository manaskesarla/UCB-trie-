// ucb_trie.hpp - UCB scoring, prefix-hierarchical borrowing, lazy decay,
// suggest(prefix, k) and the feedback events.
//
//   rate  = (picked + alpha * prior) / (shown + alpha)              exploit
//   bonus = c * sqrt( ln(max(1, N(p))) / (shown + alpha) )          explore
//   prior : parent prefix context -> word's global stats -> r0
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "heap.hpp"
#include "rng.hpp"
#include "stats_table.hpp"
#include "trie.hpp"

namespace ucb {

enum class Policy { UCB = 0, Popularity = 1 };

struct Config {
    int k = 5;                 // suggestions shown
    double c = 0.5;            // exploration strength
    double alpha = 2.0;        // prior strength (virtual impressions) > 0
    int depth = 1;             // parent prefixes to borrow from; -1 = none
    double half_life = 500.0;  // in queries; 0 = no decay
    double r0 = 0.05;          // default pick-rate
    uint32_t seed = 42;        // tie-break / simulator seed
    Policy policy = Policy::UCB;
};

struct Suggestion {
    TrieNode *word;
    double score;
};

struct ScoreBreakdown {
    double shown = 0, picked = 0, prior = 0, rate = 0, bonus = 0, score = 0;
};

void decay(Stats &s, long now, double gamma);   // lazy, O(1)

class UCBTrie {
public:
    explicit UCBTrie(const Config &cfg = Config{});

    void set_config(const Config &cfg);
    const Config &config() const { return cfg_; }

    Status insert(const std::string &word);
    Status remove(const std::string &word);
    bool contains(const std::string &word) const { return trie_.contains(word); }

    Status suggest(const std::string &prefix, int k, std::vector<Suggestion> &out);
    Status record_click(const std::string &prefix, const std::string &word);
    Status record_typed(const std::string &prefix, const std::string &word);

    double prior(TrieNode *p, TrieNode *w);
    double score(TrieNode *p, TrieNode *w, ScoreBreakdown *out = nullptr);

    Trie &trie() { return trie_; }
    const Trie &trie() const { return trie_; }
    StatsTable &table() { return table_; }
    double gamma() const { return gamma_; }
    long clock() const { return clock_; }
    long n_queries() const { return n_queries_; }
    long n_clicks() const { return n_clicks_; }
    long n_typed() const { return n_typed_; }

private:
    void collect(TrieNode *n, TrieNode *p, MinHeap &h);
    Status resolve(const std::string &prefix, const std::string &word, TrieNode *&p, TrieNode *&w);

    Trie trie_;
    StatsTable table_;
    Config cfg_;
    Rng rng_;
    double gamma_ = 1.0;
    long clock_ = 0;               // logical query clock
    long n_queries_ = 0, n_clicks_ = 0, n_typed_ = 0;
};

}  // namespace ucb
