"""The core Trie: insert, search, delete, prefix walk.

Every node keeps a parent pointer (for borrowing statistics from the parent
prefix) and a node id that is never reused. Word ids are never reused either,
so a deleted-then-reinserted word never inherits stale statistics.
"""
from typing import List, Optional

ALPHABET = 26
MAX_WORD_LEN = 64


class Status:
    OK = 0
    INVALID = -1
    NOMEM = -2
    DUPLICATE = -3
    NOT_FOUND = -4
    NOT_CANDIDATE = -5
    NOT_DISPLAYED = -6

    MESSAGES = {
        0: "ok",
        -1: "invalid input (use letters a-z, 1-64 characters)",
        -2: "out of memory",
        -3: "already present",
        -4: "not found",
        -5: "word does not start with the prefix",
        -6: "word was not displayed for this prefix",
    }

    @staticmethod
    def message(code: int) -> str:
        return Status.MESSAGES.get(code, "unknown error")


class Stats:
    """Decayed counters for one statistics record."""
    __slots__ = ("shown", "picked", "last_t")

    def __init__(self, last_t: int = 0):
        self.shown = 0.0
        self.picked = 0.0
        self.last_t = last_t


def normalize_word(text: str) -> Optional[str]:
    """Lowercase a-z only (A-Z folded), 1..MAX_WORD_LEN chars; None if invalid."""
    if text is None or not (1 <= len(text) <= MAX_WORD_LEN):
        return None
    out = []
    for ch in text:
        if "A" <= ch <= "Z":
            ch = chr(ord(ch) - ord("A") + ord("a"))
        if not ("a" <= ch <= "z"):
            return None
        out.append(ch)
    return "".join(out)


class TrieNode:
    __slots__ = ("child", "parent", "node_id", "n_children", "is_word",
                 "word_id", "word", "global_stats", "exposure")

    def __init__(self, parent: Optional["TrieNode"], node_id: int):
        self.child: List[Optional[TrieNode]] = [None] * ALPHABET
        self.parent = parent
        self.node_id = node_id
        self.n_children = 0
        self.is_word = False
        self.word_id = 0
        self.word: Optional[str] = None
        self.global_stats = Stats()   # word stats over all prefixes (terminal nodes)
        self.exposure = Stats()       # N(p): impressions for this prefix context


class Trie:
    def __init__(self):
        self.next_node_id = 0
        self.next_word_id = 0
        self.n_words = 0
        self.n_nodes = 0
        self.root = self._new_node(None)

    def _new_node(self, parent: Optional[TrieNode]) -> TrieNode:
        node = TrieNode(parent, self.next_node_id)
        self.next_node_id += 1
        self.n_nodes += 1
        return node

    def insert(self, word: str):
        """O(L). Returns (status, node)."""
        w = normalize_word(word)
        if w is None:
            return Status.INVALID, None
        cur = self.root
        for ch in w:
            c = ord(ch) - ord("a")
            if cur.child[c] is None:
                cur.child[c] = self._new_node(cur)
                cur.n_children += 1
            cur = cur.child[c]
        if cur.is_word:
            return Status.DUPLICATE, cur
        cur.is_word = True
        cur.word = w
        cur.word_id = self.next_word_id        # never reused
        self.next_word_id += 1
        cur.global_stats = Stats()
        self.n_words += 1
        return Status.OK, cur

    def find_node(self, prefix: str) -> Optional[TrieNode]:
        """O(L): node for `prefix` (word or not), or None."""
        p = normalize_word(prefix)
        if p is None:
            return None
        cur = self.root
        for ch in p:
            cur = cur.child[ord(ch) - ord("a")]
            if cur is None:
                return None
        return cur

    def contains(self, word: str) -> bool:
        node = self.find_node(word)
        return node is not None and node.is_word

    def delete(self, word: str):
        """O(L). Returns (status, deleted word id)."""
        w = normalize_word(word)
        if w is None:
            return Status.INVALID, None
        cur = self.find_node(w)
        if cur is None or not cur.is_word:
            return Status.NOT_FOUND, None
        wid = cur.word_id
        cur.is_word = False
        cur.word = None
        self.n_words -= 1
        # free nodes back toward the root while they are unused
        while cur is not self.root and not cur.is_word and cur.n_children == 0:
            parent = cur.parent
            for c in range(ALPHABET):
                if parent.child[c] is cur:
                    parent.child[c] = None
                    parent.n_children -= 1
                    break
            self.n_nodes -= 1
            cur = parent
        return Status.OK, wid
