"""UCB-Trie: UCB scoring, prefix-hierarchical borrowing, lazy decay,
suggest(prefix, k) and the feedback events.

    rate  = (picked + alpha * prior) / (shown + alpha)               exploit
    bonus = c * sqrt( ln(max(1, N(p))) / (shown + alpha) )           explore
    prior : parent prefix context -> word's global stats -> r0
"""
import math
from dataclasses import dataclass, replace
from typing import List, Optional, Tuple

from heap import HeapItem, MinHeap
from rng import Rng
from stats_table import StatsTable
from trie import ALPHABET, Stats, Status, Trie, TrieNode, normalize_word

POLICY_UCB = 0
POLICY_POPULARITY = 1


@dataclass
class UCBConfig:
    k: int = 5                 # suggestions shown
    c: float = 0.5             # exploration strength
    alpha: float = 2.0         # prior strength (virtual impressions) > 0
    depth: int = 1             # parent prefixes to borrow from; -1 = none
    half_life: float = 500.0   # in queries; 0 = no decay
    r0: float = 0.05           # default pick-rate
    seed: int = 42             # tie-break / simulator seed
    policy: int = POLICY_UCB

    def copy(self, **changes) -> "UCBConfig":
        return replace(self, **changes)


@dataclass
class Suggestion:
    word: TrieNode
    score: float


@dataclass
class ScoreBreakdown:
    shown: float = 0.0
    picked: float = 0.0
    prior: float = 0.0
    rate: float = 0.0
    bonus: float = 0.0
    score: float = 0.0


def decay(s: Stats, now: int, gamma: float) -> None:
    """Lazy decay: O(1), applied only when a record is touched."""
    if now <= s.last_t:            # zero elapsed or time reversal
        return
    if gamma < 1.0:
        f = math.pow(gamma, float(now - s.last_t))
        s.shown *= f
        s.picked *= f
        if s.shown < 1e-12:
            s.shown = 0.0          # underflow -> negligible old evidence
        if s.picked < 1e-12:
            s.picked = 0.0
    s.last_t = now


class UCBTrie:
    def __init__(self, cfg: Optional[UCBConfig] = None):
        cfg = cfg or UCBConfig()
        self.trie = Trie()
        self.table = StatsTable(64)
        self.cfg = cfg
        self.rng = Rng(cfg.seed)
        self.clock = 0             # logical query clock
        self.n_queries = self.n_clicks = self.n_typed = 0
        self.gamma = 1.0
        self.set_config(cfg)

    # ---------- configuration ----------
    def set_config(self, cfg: UCBConfig) -> None:
        if cfg.seed != self.cfg.seed:
            self.rng.seed(cfg.seed)
        self.cfg = cfg
        self.gamma = math.pow(0.5, 1.0 / cfg.half_life) if cfg.half_life > 0 else 1.0

    # ---------- dictionary operations ----------
    def insert(self, word: str) -> int:
        rc, node = self.trie.insert(word)
        if rc == Status.OK:
            node.global_stats.last_t = self.clock
        return rc

    def delete(self, word: str) -> int:
        rc, wid = self.trie.delete(word)
        if rc == Status.OK:
            self.table.remove_word(wid)
        return rc

    def contains(self, word: str) -> bool:
        return self.trie.contains(word)

    # ---------- scoring ----------
    def prior(self, p: TrieNode, w: TrieNode) -> float:
        """r0 -> global(w) -> ancestors of p (up to depth), farthest first."""
        A = self.cfg.alpha
        if self.cfg.depth < 0:
            return self.cfg.r0                     # borrowing switched off
        g = w.global_stats
        decay(g, self.clock, self.gamma)
        mu = (g.picked + A * self.cfg.r0) / (g.shown + A)

        anc = []
        q = p.parent
        while q is not None and q.parent is not None and len(anc) < self.cfg.depth:
            anc.append(q)                          # skip the empty root prefix
            q = q.parent
        for node in reversed(anc):
            e = self.table.find(node.node_id, w.word_id)
            if e is not None:
                decay(e.s, self.clock, self.gamma)
                mu = (e.s.picked + A * mu) / (e.s.shown + A)
        return mu

    def score(self, p: TrieNode, w: TrieNode, breakdown: bool = False):
        b = ScoreBreakdown()
        if self.cfg.policy == POLICY_POPULARITY:
            g = w.global_stats
            decay(g, self.clock, self.gamma)
            b.shown, b.picked, b.score = g.shown, g.picked, g.picked
            return b if breakdown else b.score

        A = self.cfg.alpha
        b.prior = self.prior(p, w)
        e = self.table.find(p.node_id, w.word_id)
        if e is not None:
            decay(e.s, self.clock, self.gamma)
            b.shown, b.picked = e.s.shown, e.s.picked
        decay(p.exposure, self.clock, self.gamma)
        b.rate = (b.picked + A * b.prior) / (b.shown + A)
        b.bonus = self.cfg.c * math.sqrt(math.log(max(1.0, p.exposure.shown)) / (b.shown + A))
        b.score = b.rate + b.bonus
        return b if breakdown else b.score

    # ---------- suggest(prefix, k) ----------
    def _collect(self, n: Optional[TrieNode], p: TrieNode, h: MinHeap) -> None:
        if n is None:
            return
        if n.is_word:
            h.offer(HeapItem(n, self.score(p, n), self.rng.next()))
        for c in range(ALPHABET):
            if n.child[c] is not None:
                self._collect(n.child[c], p, h)

    def suggest(self, prefix: str, k: int) -> Tuple[int, List[Suggestion]]:
        if k <= 0:
            return Status.INVALID, []
        pre = normalize_word(prefix)
        if pre is None:
            return Status.INVALID, []
        p = self.trie.find_node(pre)
        if p is None:
            return Status.NOT_FOUND, []

        self.clock += 1
        now = self.clock
        self.n_queries += 1
        decay(p.exposure, now, self.gamma)

        h = MinHeap(k)
        self._collect(p, p, h)
        ranked = h.sort_desc()

        # only AFTER the slate is fixed: count the impressions
        out = []
        for it in ranked:
            w = it.word
            out.append(Suggestion(w, it.score))
            e = self.table.get_or_create(p.node_id, w.word_id, now)
            decay(e.s, now, self.gamma)
            e.s.shown += 1.0
            decay(w.global_stats, now, self.gamma)
            w.global_stats.shown += 1.0
        p.exposure.shown += float(len(out))
        return Status.OK, out

    # ---------- feedback events ----------
    def _resolve(self, prefix: str, word: str):
        pb, wb = normalize_word(prefix), normalize_word(word)
        if pb is None or wb is None:
            return Status.INVALID, None, None
        if not wb.startswith(pb):
            return Status.NOT_CANDIDATE, None, None
        p, w = self.trie.find_node(pb), self.trie.find_node(wb)
        if p is None or w is None or not w.is_word:
            return Status.NOT_FOUND, None, None
        return Status.OK, p, w

    def record_click(self, prefix: str, word: str) -> int:
        """User clicked a displayed suggestion: +1 picked."""
        rc, p, w = self._resolve(prefix, word)
        if rc != Status.OK:
            return rc
        e = self.table.find(p.node_id, w.word_id)
        if e is None:
            return Status.NOT_DISPLAYED
        decay(e.s, self.clock, self.gamma)
        if e.s.shown <= 0.0:
            return Status.NOT_DISPLAYED
        e.s.picked = min(e.s.picked + 1.0, e.s.shown)          # picked <= shown
        g = w.global_stats
        decay(g, self.clock, self.gamma)
        g.picked = min(g.picked + 1.0, g.shown)
        self.n_clicks += 1
        return Status.OK

    def record_typed(self, prefix: str, word: str) -> int:
        """User typed a full word that was not shown: +1 shown and +1 picked."""
        rc, p, w = self._resolve(prefix, word)
        if rc != Status.OK:
            return rc
        e = self.table.get_or_create(p.node_id, w.word_id, self.clock)
        decay(e.s, self.clock, self.gamma)
        e.s.shown += 1.0
        e.s.picked += 1.0
        g = w.global_stats
        decay(g, self.clock, self.gamma)
        g.shown += 1.0
        g.picked += 1.0
        decay(p.exposure, self.clock, self.gamma)
        p.exposure.shown += 1.0
        self.n_typed += 1
        return Status.OK
