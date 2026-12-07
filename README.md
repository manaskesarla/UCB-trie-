# UCB-Trie

**An adaptive autocomplete data structure that learns which suggestions to show.**

Course: 1BAI303 Data Structures and Applications · Capstone AAT

UCB-Trie is a Trie that finds candidate words by prefix, where every prefix node also keeps
learning statistics, and the candidates are ranked with a UCB (Upper Confidence Bound) score —
the same exploration rule used in Monte-Carlo Tree Search. It is implemented three times, in
**C**, **Python** and **C++**, with the same algorithm, the same menu and the same simulator.

---

## 1. The problem

When you type `ca` in a search box, the app suggests a few completions — *cat, car, cab*. Most
systems rank these by popularity. That creates a trap:

> A word that is never shown can never be picked, and a word that is never picked is never shown.

New, rare or newly trending words stay buried (the *rich-get-richer feedback loop*). UCB-Trie still
shows the words that are clearly good, but also gives promising, under-tested words a controlled
chance to be shown, learns from what users actually pick, and gradually forgets old behaviour so
it keeps up when tastes change.

## 2. How it works

```
 user types "ca"
      │
      ▼
 ① Trie ──────────► walk 2 characters to the prefix node p ("ca")
      │
      ▼
 ② Stats hash table   key = (prefix id, word id) → shown, picked, last update
      │               (lookup only — never allocates while scoring)
      ▼
 ③ UCB score per word = estimated pick-rate + exploration bonus
      │               (prior borrowed from parent prefix "c" → word's global stats → r0)
      ▼
 ④ Min-heap of size k keeps the best k scores (O(M log k))
      │
      ▼
 ⑤ Show k suggestions → user clicks / types a word / skips → feedback updates the stats ↺
```

### The three hand-written data structures

| Structure | What it stores | Its job |
|---|---|---|
| **Trie** (core) | Nodes with `child[26]`, `parent`, `is_word`, never-reused node id and word id, global word stats, prefix exposure `N(p)` | Finds all words under a prefix; provides the prefix hierarchy used for learning |
| **Hash table** (separate chaining, resizes at load 0.75) | One record per *(prefix, word)*: times shown, times picked, last update time | O(1) expected lookup of a word's statistics *in a given prefix context* |
| **Min-heap** (size k) | *(word, score, tie-key)*; root = weakest of the current best k | Selects the top-k suggestions in O(M log k) instead of sorting all M candidates |

### The ranking formula

For candidate word `w` under prefix `p`, with `m = shown(p,w)`, `r = picked(p,w)`:

```
rate(p,w)  = ( r + α·μ0(p,w) ) / ( m + α )                     exploit
bonus(p,w) = c · sqrt( ln(max(1, N(p))) / ( m + α ) )          explore
score(p,w) = rate + bonus                                      always finite
```

* `N(p)` – (decayed) number of impressions generated for prefix `p`.
* `c` – exploration strength; `α` – prior strength in "virtual impressions".

### Prefix-hierarchical prior (the key idea)

When a prefix has little evidence about a word it **borrows** a starting estimate from its parent
prefix, then from the word's overall statistics, then from a default rate:

```
("ca", car) ─borrows from─▶ ("c", car) ─▶ global stats of "car" ─▶ r0

μ_global(w) = ( picked_g + α·r0 ) / ( shown_g + α )
μ0(p,w)     = ( picked(parent(p),w) + α·μ_global(w) ) / ( shown(parent(p),w) + α )
```

`depth D` (default 1) is how many parent prefixes are consulted. `D = 0` uses only the global
stats; `D = -1` switches borrowing off (prior = `r0`). As soon as a prefix collects its own
evidence (`m ≫ α`) the borrowed estimate fades out. This only works because a Trie has
parent–child prefixes — a hash table or flat list has no "parent prefix" to borrow from.

### Lazy decay

The clock is **logical**: `now` = number of queries processed. Every statistics record stores its
last update time and is decayed only when it is touched:

```
gamma  = 0.5 ^ (1 / half_life)          e.g. half_life = 500 queries
factor = gamma ^ (now − last_update)
shown *= factor;  picked *= factor;  last_update = now
```

The same rule is applied to context records, global word stats and prefix exposure `N(p)`. The
program never scans the whole Trie to "age" data. Because of decay `N(p)` stays bounded, so the
exploration bonus never reaches zero — this is intentional for a setting where tastes drift.

### Feedback events

| Event | shown | picked |
|---|---|---|
| Candidate displayed | +1 for that (prefix, word) | – |
| User clicks a displayed candidate | – | +1 |
| User selects nothing | – | – |
| User types a full word that was not shown | +1 | +1 |

Only *displayed* candidates are counted as shown (never the ones merely scanned), and the counts
are added **after** the slate is fixed. Every event also updates the word's global statistics.
Ties between equal scores are broken by a seeded pseudo-random key, so ties are fair across the
alphabet but runs are reproducible.

## 3. Operations and time complexity

`L` = length of word/prefix · `M` = words under the prefix · `k` = suggestions · `H` = hash lookup (O(1) expected) · `D` = prior depth

| Operation | What it does | Time |
|---|---|---|
| `insert(word)` | Create missing nodes, mark the word end, assign a fresh word id | O(L) |
| `search(word)` | Walk the letters, check the word-end marker | O(L) |
| `delete(word)` | Clear the marker, free unused nodes, remove its statistics | O(L) + table scan for its records |
| `suggest(prefix, k)` | Reach prefix node, score each word below it, keep top-k in the heap, sort, then count impressions | O(L + M·(D+1)·H + M log k) |
| `record_click(prefix, word)` | Reward a displayed suggestion | O(L + H) |
| `record_typed(prefix, word)` | Word typed without being shown: shown + picked | O(L + H) |
| decay (lazy) | Reduce old counts only when a record is accessed | O(1) per record |

## 4. Edge cases handled

| Case | Behaviour |
|---|---|
| Empty Trie / unknown prefix | "No suggestions" message, no crash |
| Duplicate insert | Reported as already present, no second copy |
| Delete missing word | "Not found" message |
| Invalid input | Uppercase is folded to lowercase; other non a–z characters, empty or over-long (> 64) strings are rejected |
| `k ≤ 0` / `k > matches` | Rejected / returns all available matches |
| Word never shown | Uses the borrowed estimate — no division by zero |
| Click on a word that was not displayed | Rejected; the word is recorded as *typed* instead |
| Deleted then re-inserted word | Gets a new word id, so stale statistics never attach to it |
| Memory failure (C) | Every `malloc` is checked; all memory is freed on exit |

## 5. Repository layout

```
UCB-trie-/
├── README.md
├── data/
│   └── dictionary.txt          sample dictionary (one word per line)
├── c/                          C implementation (C99)
│   ├── ucb_trie.h              all types and prototypes
│   ├── trie.c                  Trie: insert / search / delete / prefix walk
│   ├── stats_table.c           hash table with separate chaining
│   ├── heap.c                  size-k min-heap: push, replace-min, sort
│   ├── ucb.c                   scoring, borrowing, decay, suggest, click/typed events
│   ├── simulator.c             UCB-Trie vs popularity simulation
│   ├── main.c                  menu-driven program
│   ├── tests.c                 unit tests
│   └── Makefile
├── python/                     Python 3 implementation (standard library only)
│   ├── trie.py  stats_table.py  heap.py  rng.py
│   ├── ucb_trie.py  simulator.py  main.py
│   └── test_ucb_trie.py
└── cpp/                        C++17 implementation
    ├── trie.hpp/.cpp  stats_table.hpp/.cpp  heap.hpp/.cpp  rng.hpp
    ├── ucb_trie.hpp/.cpp  simulator.hpp/.cpp  main.cpp
    ├── tests.cpp
    └── Makefile
```

All three versions use the same xorshift32 random generator, the same insertion order and the same
floating-point formulas, so the simulator prints the **same quality numbers** in every language for
the same settings (only the timing differs).

## 6. Build and run

### C

```bash
cd c
make            # builds ./ucb_trie and ./tests
./ucb_trie ../data/dictionary.txt
make test
```

### Python (3.8+)

```bash
cd python
python3 main.py ../data/dictionary.txt
python3 test_ucb_trie.py
```

### C++

```bash
cd cpp
make            # builds ./ucb_trie and ./tests
./ucb_trie ../data/dictionary.txt
make test
```

The dictionary argument is optional; it can also be loaded from the menu (option 6).

## 7. The menu-driven program

```
=========== UCB-Trie Autocomplete ===========
 1. Insert word                 5. Show statistics for a prefix
 2. Delete word                 6. Load dictionary from file
 3. Search word                 7. Run simulation (UCB-Trie vs popularity)
 4. Type a prefix -> get k suggestions -> click one / type a word / skip
 8. Settings (k, c, alpha, depth, half-life, r0, seed)   0. Exit
=============================================
```

After option 4 shows the suggestions you can:

* enter the **number** of a suggestion → a click,
* enter a **word** → if it was shown it is a click, otherwise a typed completion (a word that is
  not yet in the dictionary is inserted first, so new words can be discovered),
* press **Enter** → no selection.

**Live demo:** load `data/dictionary.txt` → type `ca` several times and pick `car` → watch the
statistics and ranking change with option 5 → type the new word `cafe` a few times and see it
being discovered → run option 7 to compare against a popularity-only Trie.

## 8. How we show it works — the simulator

Option 7 runs a built-in simulator with users whose word preferences are known (Zipf-distributed
over a fixed word list). Halfway through, the preferences are reshuffled (a *trend shift*). Every
query picks a target word and a prefix of length 1–3. The user examines suggestion slot *i* with
probability 1.0, 0.7, 0.5, 0.35, 0.25, … (position bias) and clicks the target if they see it;
otherwise they type the full word with probability 0.6. All systems receive the same query stream.

| Compared systems | Measured |
|---|---|
| 1. Popularity-ranked Trie | **Hit@k** – was the wanted word among the suggestions? |
| 2. UCB-Trie without borrowing | **MRR** – mean reciprocal rank of the wanted word |
| 3. UCB-Trie without decay | **Short-prefix Hit@k** – quality for 1–2 letter prefixes (tests borrowing) |
| 4. Full UCB-Trie | **Hit@k before / after the shift**, **recovery time** (tests decay), **speed and memory** |

The expected results are hypotheses to be confirmed by the simulation, not assumed: UCB-Trie should
stay close to popularity on stable preferences, beat it after the trend shift, and give sensible
suggestions for short prefixes earlier than a bandit without borrowing.

## 9. Default settings

| Setting | Default | Meaning |
|---|---|---|
| `k` | 5 | suggestions shown |
| `c` | 0.5 | exploration strength |
| `alpha` | 2.0 | prior strength (virtual impressions) |
| `depth` | 1 | parent prefixes consulted (−1 = no borrowing) |
| `half_life` | 500 | queries after which evidence counts half (0 = no decay) |
| `r0` | 0.05 | default pick-rate |
| `seed` | 42 | seed for tie-breaking and the simulator |

## 10. Scope

Out of scope for now: Unicode and multi-word queries, saving to disk, and speed-ups that skip
parts of the Trie (safe upper-bound pruning is a possible research extension). The score is a
UCB-*inspired* heuristic for a slate of k suggestions; the classical UCB1 regret guarantee is not
claimed.

## References

1. P. Auer, N. Cesa-Bianchi, P. Fischer. "Finite-time Analysis of the Multiarmed Bandit Problem." *Machine Learning*, 2002.
2. L. Kocsis, C. Szepesvári. "Bandit Based Monte-Carlo Planning." *ECML*, 2006.
3. A. Garivier, E. Moulines. "On Upper-Confidence Bound Policies for Switching Bandit Problems." *ALT*, 2011.
4. Y. Yue, S. A. Hong, C. Guestrin. "Hierarchical Exploration for Accelerating Contextual Bandits." *ICML*, 2012.
5. "Query Completion Using Bandits for Engines Aggregation." arXiv:1709.04095.
6. "Counterfactual Learning To Rank for Utility-Maximizing Query Autocompletion." arXiv:2204.10936.
7. E. Fredkin. "Trie Memory." *Communications of the ACM*, 1960.
