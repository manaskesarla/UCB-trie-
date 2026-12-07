// heap.hpp - hand-written array-based min-heap holding at most k items.
// The root is the weakest of the current best k: O(M log k) for M candidates.
#pragma once
#include <cstdint>
#include <vector>
#include "trie.hpp"

namespace ucb {

struct HeapItem {
    TrieNode *word = nullptr;
    double score = 0.0;
    uint32_t tie = 0;        // seeded random tie-break key
};

bool item_less(const HeapItem &x, const HeapItem &y);

class MinHeap {
public:
    explicit MinHeap(int k) : k_(k) { if (k > 0) a_.reserve(static_cast<std::size_t>(k)); }

    void push(const HeapItem &it);
    void replace_min(const HeapItem &it);
    HeapItem pop_min();
    void offer(const HeapItem &it);              // keep the best k
    std::vector<HeapItem> sort_desc();           // empties the heap; [0] is best

    int size() const { return static_cast<int>(a_.size()); }
    const HeapItem &top() const { return a_[0]; }

private:
    void sift_up(std::size_t i);
    void sift_down(std::size_t i);

    int k_;
    std::vector<HeapItem> a_;
};

}  // namespace ucb
