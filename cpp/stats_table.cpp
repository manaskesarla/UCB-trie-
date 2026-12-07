// stats_table.cpp - separate chaining; doubles at load factor 0.75.
#include "stats_table.hpp"
#include <cstdint>

namespace ucb {

StatsTable::StatsTable(std::size_t nbuckets) : buckets_(nbuckets < 8 ? 8 : nbuckets) {}

StatsTable::~StatsTable() { clear(); }

void StatsTable::clear() {
    // unlink chains iteratively so destruction never recurses deeply
    for (auto &head : buckets_) {
        while (head) head = std::move(head->next);
    }
    count_ = 0;
}

std::size_t StatsTable::hash(unsigned pid, unsigned wid, std::size_t n) {
    uint64_t h = static_cast<uint64_t>(pid) * 2654435761u;
    h ^= static_cast<uint64_t>(wid) + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return static_cast<std::size_t>(h % n);
}

Entry *StatsTable::find(unsigned pid, unsigned wid) const {
    for (Entry *e = buckets_[hash(pid, wid, buckets_.size())].get(); e; e = e->next.get())
        if (e->prefix_id == pid && e->word_id == wid) return e;
    return nullptr;
}

void StatsTable::resize(std::size_t new_n) {
    std::vector<std::unique_ptr<Entry>> nb(new_n);
    for (auto &head : buckets_) {
        while (head) {
            std::unique_ptr<Entry> e = std::move(head);
            head = std::move(e->next);
            std::size_t h = hash(e->prefix_id, e->word_id, new_n);
            e->next = std::move(nb[h]);
            nb[h] = std::move(e);
        }
    }
    buckets_.swap(nb);
}

Entry *StatsTable::get_or_create(unsigned pid, unsigned wid, long now) {
    if (Entry *e = find(pid, wid)) return e;
    if (static_cast<double>(count_ + 1) > 0.75 * static_cast<double>(buckets_.size()))
        resize(buckets_.size() * 2);
    auto e = std::make_unique<Entry>();
    e->prefix_id = pid;
    e->word_id = wid;
    e->s.last_t = now;
    std::size_t h = hash(pid, wid, buckets_.size());
    e->next = std::move(buckets_[h]);
    buckets_[h] = std::move(e);
    ++count_;
    return buckets_[h].get();
}

std::size_t StatsTable::remove_word(unsigned wid) {
    std::size_t removed = 0;
    for (auto &head : buckets_) {
        std::unique_ptr<Entry> *link = &head;
        while (*link) {
            if ((*link)->word_id == wid) {
                *link = std::move((*link)->next);
                ++removed;
            } else {
                link = &(*link)->next;
            }
        }
    }
    count_ -= removed;
    return removed;
}

}  // namespace ucb
