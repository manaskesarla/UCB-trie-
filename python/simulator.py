"""Compares four systems on the same simulated traffic:

  1. Popularity-ranked Trie        (rank by global pick count, no decay)
  2. UCB-Trie without borrowing    (prior = r0 only)
  3. UCB-Trie without decay        (half-life = 0)
  4. Full UCB-Trie

Users want words with Zipf-distributed preferences; at `drift_at` the
preferences are reshuffled (trend shift). Each query picks a target and a
prefix of length 1-3. Position-biased click model: slot i is examined with
probability EXAM[i]; a user who does not find the word types it in full
with probability P_TYPE. Same algorithm and random numbers as the C version.
"""
import time
from dataclasses import dataclass
from typing import List, Optional

from rng import Rng
from ucb_trie import POLICY_POPULARITY, POLICY_UCB, UCBConfig, UCBTrie

SIM_WORDS = [
    "cat", "car", "cab", "card", "care", "cart", "case", "cash", "cast", "castle",
    "catch", "cable", "cabin", "camel", "camera", "camp", "candle", "candy", "cap", "capital",
    "captain", "carbon", "carpet", "carrot", "cafe", "cell", "center", "chair", "chalk", "change",
    "channel", "chart", "cheese", "chess", "child", "circle", "city", "class", "clean", "clock",
    "cloud", "coat", "code", "coffee", "coin", "data", "date", "day", "deal", "debug",
    "deep", "desk", "dog", "door", "dream", "game", "garden", "gate", "gift", "glass",
    "graph", "green", "map", "mark", "memory", "page", "paper", "path", "point", "search",
    "sort", "stack", "start", "table", "text", "tree", "trie", "seed", "sea", "seat",
]

EXAM = [1.0, 0.7, 0.5, 0.35, 0.25, 0.18, 0.13, 0.1]
P_TYPE = 0.6
SYSTEM_NAMES = ["Popularity Trie", "UCB-Trie (no borrowing)",
                "UCB-Trie (no decay)", "UCB-Trie (full)"]


@dataclass
class SimResult:
    name: str
    hit_at_k: float
    mrr: float
    short_hit: float
    hit_before: float
    hit_after: float
    recovery: int            # queries after the shift; -1 = not recovered
    us_per_query: float
    records: int
    bytes: Optional[int] = None


def _shuffle(n: int, rng: Rng) -> List[int]:
    perm = list(range(n))
    for i in range(n - 1, 0, -1):
        j = rng.next() % (i + 1)
        perm[i], perm[j] = perm[j], perm[i]
    return perm


def _window_mean(psum: List[int], a: int, b: int) -> float:
    return (psum[b] - psum[a]) / (b - a) if b > a else 0.0


def run_simulation(base: UCBConfig, n_queries: int = 20000,
                   drift_at: Optional[int] = None) -> List[SimResult]:
    nw = len(SIM_WORDS)
    if n_queries <= 0:
        raise ValueError("n_queries must be positive")
    if drift_at is None or drift_at < 0 or drift_at > n_queries:
        drift_at = n_queries // 2

    # ---- the query stream: identical for every system ----
    ws = Rng(base.seed ^ 0xA5A5A5A5)
    perm1 = _shuffle(nw, ws)
    perm2 = _shuffle(nw, ws)
    cum, total = [], 0.0
    for r in range(nw):
        total += 1.0 / float(r + 1)
        cum.append(total)

    targets, plens = [], []
    for q in range(n_queries):
        perm = perm1 if q < drift_at else perm2
        x = ws.random() * total
        r = 0
        while r < nw - 1 and cum[r] <= x:
            r += 1
        t = perm[r]
        targets.append(t)
        maxl = min(3, len(SIM_WORDS[t]))
        plens.append(1 + ws.next() % maxl)

    # ---- run each system on the same stream ----
    results = []
    for sysno in range(4):
        cfg = base.copy(policy=POLICY_UCB)
        if sysno == 0:
            cfg = cfg.copy(policy=POLICY_POPULARITY, half_life=0.0)
        elif sysno == 1:
            cfg = cfg.copy(depth=-1)
        elif sysno == 2:
            cfg = cfg.copy(half_life=0.0)

        u = UCBTrie(cfg)
        for w in SIM_WORDS:
            u.insert(w)
        ur = Rng(base.seed ^ 0x5BD1E995)
        hits = short_hits = short_n = 0
        rr = 0.0
        psum = [0] * (n_queries + 1)

        t0 = time.perf_counter()
        for q in range(n_queries):
            word = SIM_WORDS[targets[q]]
            prefix = word[:plens[q]]
            _, slate = u.suggest(prefix, cfg.k)
            pos = -1
            for i, s in enumerate(slate):
                if s.word.word == word:
                    pos = i
                    break
            u1, u2 = ur.random(), ur.random()
            hit = 1 if pos >= 0 else 0
            if hit:
                rr += 1.0 / float(pos + 1)
                ex = EXAM[pos] if pos < len(EXAM) else EXAM[-1]
                if u1 < ex or u2 < P_TYPE:
                    u.record_click(prefix, word)
            elif u2 < P_TYPE:
                u.record_typed(prefix, word)
            hits += hit
            if plens[q] <= 2:
                short_n += 1
                short_hits += hit
            psum[q + 1] = psum[q] + hit
        t1 = time.perf_counter()

        recovery = -1
        if 0 < drift_at < n_queries:
            w0 = drift_at - 1000 if drift_at > 1000 else 0
            target_rate = 0.9 * _window_mean(psum, w0, drift_at)
            R = 500
            for t in range(drift_at, n_queries - R + 1):
                if _window_mean(psum, t, t + R) >= target_rate:
                    recovery = t - drift_at
                    break

        results.append(SimResult(
            name=SYSTEM_NAMES[sysno],
            hit_at_k=hits / n_queries,
            mrr=rr / n_queries,
            short_hit=short_hits / short_n if short_n else 0.0,
            hit_before=_window_mean(psum, 0, drift_at),
            hit_after=_window_mean(psum, drift_at, n_queries),
            recovery=recovery,
            us_per_query=1e6 * (t1 - t0) / n_queries,
            records=u.table.count,
        ))
    return results


def print_simulation(base: UCBConfig, n_queries: int, drift_at: int,
                     results: List[SimResult]) -> None:
    print(f"\nSimulation: {len(SIM_WORDS)} words, {n_queries} queries, "
          f"trend shift at query {drift_at}")
    print(f"k={base.k}  c={base.c:.2f}  alpha={base.alpha:.2f}  depth={base.depth}  "
          f"half-life={base.half_life:.0f}  r0={base.r0:.3f}  seed={base.seed}\n")
    print(f"{'System':<24} {'Hit@k':>7} {'MRR':>7} {'Short':>7} {'Before':>7} "
          f"{'After':>7} {'Recovery':>9} {'us/query':>9} {'Records':>8}")
    for r in results:
        rec = "never" if r.recovery < 0 else str(r.recovery)
        print(f"{r.name:<24} {r.hit_at_k:7.4f} {r.mrr:7.4f} {r.short_hit:7.4f} "
              f"{r.hit_before:7.4f} {r.hit_after:7.4f} {rec:>9} {r.us_per_query:9.2f} "
              f"{r.records:8d}")
    print("\nHit@k = target among the k suggestions; Short = Hit@k for 1-2 letter prefixes;\n"
          "Before/After = Hit@k before/after the trend shift; Recovery = queries after the\n"
          "shift until a 500-query window reaches 90% of the pre-shift Hit@k.")
