"""Hash table with separate chaining (written by hand, no dict).

Key = (prefix node id, word id); value = Stats. Lookups never allocate;
records are created only for displayed or typed words. The table doubles
when the load factor would exceed 0.75.
"""
from typing import List, Optional

from trie import Stats


class Entry:
    __slots__ = ("prefix_id", "word_id", "s", "next")

    def __init__(self, prefix_id: int, word_id: int, now: int, nxt: Optional["Entry"]):
        self.prefix_id = prefix_id
        self.word_id = word_id
        self.s = Stats(now)
        self.next = nxt


def _hash(pid: int, wid: int, n: int) -> int:
    h = (pid * 2654435761) & 0xFFFFFFFFFFFFFFFF
    h ^= (wid + 0x9E3779B97F4A7C15 + (h << 6) + (h >> 2)) & 0xFFFFFFFFFFFFFFFF
    return h % n


class StatsTable:
    def __init__(self, nbuckets: int = 64):
        self.nbuckets = max(8, nbuckets)
        self.bucket: List[Optional[Entry]] = [None] * self.nbuckets
        self.count = 0

    def find(self, pid: int, wid: int) -> Optional[Entry]:
        """O(1) expected; None when absent."""
        e = self.bucket[_hash(pid, wid, self.nbuckets)]
        while e is not None:
            if e.prefix_id == pid and e.word_id == wid:
                return e
            e = e.next
        return None

    def _resize(self, new_n: int) -> None:
        nb: List[Optional[Entry]] = [None] * new_n
        for head in self.bucket:
            e = head
            while e is not None:
                nxt = e.next
                h = _hash(e.prefix_id, e.word_id, new_n)
                e.next = nb[h]
                nb[h] = e
                e = nxt
        self.bucket = nb
        self.nbuckets = new_n

    def get_or_create(self, pid: int, wid: int, now: int) -> Entry:
        e = self.find(pid, wid)
        if e is not None:
            return e
        if self.count + 1 > 0.75 * self.nbuckets:
            self._resize(self.nbuckets * 2)
        h = _hash(pid, wid, self.nbuckets)
        e = Entry(pid, wid, now, self.bucket[h])
        self.bucket[h] = e
        self.count += 1
        return e

    def remove_word(self, wid: int) -> int:
        """Remove every record of a word (used by delete)."""
        removed = 0
        for i in range(self.nbuckets):
            prev, e = None, self.bucket[i]
            while e is not None:
                if e.word_id == wid:
                    if prev is None:
                        self.bucket[i] = e.next
                    else:
                        prev.next = e.next
                    removed += 1
                else:
                    prev = e
                e = e.next
        self.count -= removed
        return removed
