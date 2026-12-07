// stats_table.hpp - hand-written hash table with separate chaining.
// Key = (prefix node id, word id); value = Stats. Lookups never allocate.
#pragma once
#include <cstddef>
#include <memory>
#include <vector>
#include "trie.hpp"

namespace ucb {

struct Entry {
    unsigned prefix_id = 0, word_id = 0;    // key
    Stats s;
    std::unique_ptr<Entry> next;
};

class StatsTable {
public:
    explicit StatsTable(std::size_t nbuckets = 64);
    ~StatsTable();
    StatsTable(const StatsTable &) = delete;
    StatsTable &operator=(const StatsTable &) = delete;

    Entry *find(unsigned pid, unsigned wid) const;                  // O(1) expected
    Entry *get_or_create(unsigned pid, unsigned wid, long now);
    std::size_t remove_word(unsigned wid);                          // used by delete

    std::size_t count() const { return count_; }
    std::size_t nbuckets() const { return buckets_.size(); }

private:
    static std::size_t hash(unsigned pid, unsigned wid, std::size_t n);
    void resize(std::size_t new_n);
    void clear();

    std::vector<std::unique_ptr<Entry>> buckets_;
    std::size_t count_ = 0;
};

}  // namespace ucb
