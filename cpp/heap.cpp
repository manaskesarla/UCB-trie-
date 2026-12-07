// heap.cpp - min-heap with push, replace-min, pop-min and heap sort.
#include "heap.hpp"
#include <utility>

namespace ucb {

bool item_less(const HeapItem &x, const HeapItem &y) {
    if (x.score != y.score) return x.score < y.score;
    return x.tie < y.tie;
}

void MinHeap::sift_up(std::size_t i) {
    while (i > 0) {
        std::size_t p = (i - 1) / 2;
        if (!item_less(a_[i], a_[p])) break;
        std::swap(a_[i], a_[p]);
        i = p;
    }
}

void MinHeap::sift_down(std::size_t i) {
    const std::size_t n = a_.size();
    for (;;) {
        std::size_t l = 2 * i + 1, r = l + 1, s = i;
        if (l < n && item_less(a_[l], a_[s])) s = l;
        if (r < n && item_less(a_[r], a_[s])) s = r;
        if (s == i) break;
        std::swap(a_[i], a_[s]);
        i = s;
    }
}

void MinHeap::push(const HeapItem &it) {
    if (size() >= k_) return;
    a_.push_back(it);
    sift_up(a_.size() - 1);
}

void MinHeap::replace_min(const HeapItem &it) {
    a_[0] = it;
    sift_down(0);
}

HeapItem MinHeap::pop_min() {
    HeapItem top = a_[0];
    a_[0] = a_.back();
    a_.pop_back();
    if (!a_.empty()) sift_down(0);
    return top;
}

void MinHeap::offer(const HeapItem &it) {
    if (k_ <= 0) return;
    if (size() < k_) push(it);
    else if (item_less(a_[0], it)) replace_min(it);
}

std::vector<HeapItem> MinHeap::sort_desc() {
    std::vector<HeapItem> out(a_.size());
    for (std::size_t i = out.size(); i-- > 0;) out[i] = pop_min();
    return out;
}

}  // namespace ucb
