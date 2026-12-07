"""Array-based min-heap holding at most k items (written by hand, no heapq).

The root is the weakest of the current best k, so a new candidate only has
to beat the root: O(M log k) for M candidates. Items are ordered by
(score, tie) where tie is a seeded random key.
"""
from typing import List


class HeapItem:
    __slots__ = ("word", "score", "tie")

    def __init__(self, word, score: float, tie: int):
        self.word = word
        self.score = score
        self.tie = tie


def item_less(x: HeapItem, y: HeapItem) -> bool:
    if x.score != y.score:
        return x.score < y.score
    return x.tie < y.tie


class MinHeap:
    def __init__(self, k: int):
        self.k = k
        self.a: List[HeapItem] = []

    @property
    def size(self) -> int:
        return len(self.a)

    def _sift_up(self, i: int) -> None:
        a = self.a
        while i > 0:
            p = (i - 1) // 2
            if not item_less(a[i], a[p]):
                break
            a[i], a[p] = a[p], a[i]
            i = p

    def _sift_down(self, i: int) -> None:
        a, n = self.a, len(self.a)
        while True:
            l, r, s = 2 * i + 1, 2 * i + 2, i
            if l < n and item_less(a[l], a[s]):
                s = l
            if r < n and item_less(a[r], a[s]):
                s = r
            if s == i:
                break
            a[i], a[s] = a[s], a[i]
            i = s

    def push(self, it: HeapItem) -> None:
        if len(self.a) >= self.k:
            return
        self.a.append(it)
        self._sift_up(len(self.a) - 1)

    def replace_min(self, it: HeapItem) -> None:
        self.a[0] = it
        self._sift_down(0)

    def pop_min(self) -> HeapItem:
        top = self.a[0]
        last = self.a.pop()
        if self.a:
            self.a[0] = last
            self._sift_down(0)
        return top

    def offer(self, it: HeapItem) -> None:
        """Keep the best k items seen so far."""
        if self.k <= 0:
            return
        if len(self.a) < self.k:
            self.push(it)
        elif item_less(self.a[0], it):
            self.replace_min(it)

    def sort_desc(self) -> List[HeapItem]:
        """Empty the heap; element 0 of the result is the best item."""
        out = [None] * len(self.a)
        for i in range(len(out) - 1, -1, -1):
            out[i] = self.pop_min()
        return out
