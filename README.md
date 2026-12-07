<div align="center">

# 🌳 UCB-Trie

### An adaptive autocomplete data structure that *learns* which suggestions to show

![C](https://img.shields.io/badge/C-C99-00599C?logo=c&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![Python](https://img.shields.io/badge/Python-3.8%2B-3776AB?logo=python&logoColor=white)
![Dependencies](https://img.shields.io/badge/dependencies-none-brightgreen)
![Course](https://img.shields.io/badge/1BAI303-Capstone%20AAT-orange)

**Trie** for prefix lookup &nbsp;·&nbsp; **Hash table** for per-prefix learning &nbsp;·&nbsp; **Min-heap** for top-k &nbsp;·&nbsp; **UCB** for explore vs exploit

</div>

---

## 📑 Contents

1. [The problem](#-1-the-problem)
2. [Core idea](#-2-core-idea)
3. [Architecture](#-3-architecture)
4. [The three data structures](#-4-the-three-data-structures)
5. [Ranking formula](#-5-ranking-formula)
6. [Borrowing from parent prefixes](#-6-borrowing-from-parent-prefixes-the-key-idea)
7. [Lazy decay](#-7-lazy-decay)
8. [Feedback events](#-8-feedback-events)
9. [Algorithms](#-9-algorithms)
10. [Complexity](#-10-time-complexity)
11. [Edge cases](#-11-edge-cases-handled)
12. [Repository layout](#-12-repository-layout)
13. [Build and run](#-13-build-and-run)
14. [The menu program](#-14-the-menu-driven-program)
15. [Simulator](#-15-how-we-show-it-works--the-simulator)
16. [Settings](#-16-default-settings)
17. [Scope and references](#-17-scope)

---

## ❓ 1. The problem

When you type `ca` in a search box, the app suggests a few completions — *cat, car, cab*. Most
systems rank these by **popularity**. That creates a trap:

```mermaid
flowchart LR
    A["🔝 Popular words<br/>are shown"] --> B["👆 Shown words<br/>get clicked"]
    B --> C["📈 Clicks raise<br/>their popularity"]
    C --> A
    D["🆕 New / rare word"] -. "never shown" .-> E["❌ never clicked"]
    E -. "never gains popularity" .-> D

    style A fill:#dbeafe,stroke:#2563eb
    style B fill:#dbeafe,stroke:#2563eb
    style C fill:#dbeafe,stroke:#2563eb
    style D fill:#fee2e2,stroke:#dc2626
    style E fill:#fee2e2,stroke:#dc2626
```

> **A word that is never shown can never be picked, and a word that is never picked is never shown.**

New, rare or newly trending words stay buried — the *rich-get-richer feedback loop*.

**UCB-Trie fixes this.** It still shows the words that are clearly good, but also gives promising,
under-tested words a **controlled chance** to be shown, learns from what users actually pick, and
gradually **forgets old behaviour** so it keeps up when tastes change.

---

## 💡 2. Core idea

> A **Trie** finds candidate words by prefix; every prefix node also keeps **learning statistics**;
> candidates are ranked with the **UCB (Upper Confidence Bound)** formula — the same exploration
> rule used in Monte-Carlo Tree Search for chess and Go engines.

```mermaid
flowchart LR
    T["🌳 Trie<br/><i>find words by prefix</i>"] --- U(("UCB-Trie"))
    B["🎰 Multi-armed bandit<br/><i>explore vs exploit</i>"] --- U
    U --> R["✨ Self-improving<br/>autocomplete"]
    style U fill:#fef3c7,stroke:#d97706,stroke-width:2px
    style R fill:#dcfce7,stroke:#16a34a
```

### Why a Trie and not something else?

| Structure | Prefix search ("all words starting with `ca`") | Can it store learning data *per prefix*? |
|---|---|---|
| **Trie ✔** | Walk L characters to the prefix node; all completions lie below it | **Yes** — each node *is* a prefix, and nodes form a parent–child hierarchy (`c → ca → car`) |
| Hash table | No — must check every stored word | Per word only; no notion of a "parent prefix" |
| BST of strings | Range search, O(L log n), no prefix sharing | Awkward; prefixes are not nodes |
| Sorted array | Binary search for the range; inserts cost O(n) | No hierarchy |

---

## 🏗️ 3. Architecture

One query through UCB-Trie: **find → look up → score → keep top-k → show → learn**.

```mermaid
flowchart LR
    U(["⌨️ User types<br/>prefix 'ca'"]) --> T

    subgraph S1 ["① Trie"]
        T["Walk to prefix node p<br/>O(L)"]
    end

    subgraph S2 ["② Stats hash table"]
        H["Lookup (prefix, word)<br/>shown · picked · last time"]
    end

    subgraph S3 ["③ UCB score"]
        SC["pick-rate + bonus<br/>prior borrowed from 'c'"]
    end

    subgraph S4 ["④ Min-heap"]
        MH["keep best k<br/>O(M log k)"]
    end

    subgraph S5 ["⑤ Show"]
        SH["k suggestions"]
    end

    T --> H --> SC --> MH --> SH
    SH --> F{"User<br/>action"}
    F -- "click" --> L["Update stats"]
    F -- "types word" --> L
    F -- "skip" --> L
    L -. "↺ learning loop" .-> H

    style S1 fill:#eff6ff,stroke:#2563eb
    style S2 fill:#f5f3ff,stroke:#7c3aed
    style S3 fill:#fefce8,stroke:#ca8a04
    style S4 fill:#fdf2f8,stroke:#db2777
    style S5 fill:#f0fdf4,stroke:#16a34a
```

---

## 🧱 4. The three data structures

All three are **written from scratch** in every language — no library containers for the core.

```mermaid
classDiagram
    direction LR
    class TrieNode {
        +TrieNode* child[26]
        +TrieNode* parent
        +uint node_id
        +bool is_word
        +uint word_id
        +char* word
        +Stats global
        +Stats exposure
    }
    class Stats {
        +double shown
        +double picked
        +long last_t
    }
    class Entry {
        +uint prefix_id
        +uint word_id
        +Stats s
        +Entry* next
    }
    class StatsTable {
        +Entry** bucket
        +size_t nbuckets
        +size_t count
        +find(pid, wid)
        +get_or_create(pid, wid)
        +remove_word(wid)
    }
    class Heap {
        +HeapItem* a
        +int size
        +int k
        +offer(item)
        +replace_min(item)
        +sort_desc()
    }
    class HeapItem {
        +TrieNode* word
        +double score
        +uint tie
    }
    TrieNode "1" o-- "26" TrieNode : child
    TrieNode *-- Stats
    StatsTable "1" *-- "many" Entry : chains
    Entry *-- Stats
    Entry --> Entry : next
    Heap "1" *-- "k" HeapItem
    HeapItem --> TrieNode
```

| Structure | What it stores | Its job |
|---|---|---|
| 🌳 **Trie** | `child[26]`, `parent`, never-reused node id and word id, global word stats, prefix exposure `N(p)` | Finds all words under a prefix; provides the prefix hierarchy used for learning |
| #️⃣ **Hash table** (separate chaining, doubles at load 0.75) | One record per *(prefix, word)*: shown, picked, last update | O(1) expected lookup of a word's statistics *in a given prefix context* |
| ⛰️ **Min-heap** (size k) | *(word, score, tie-key)*; root = weakest of the current best k | Top-k in O(M log k) instead of sorting all M candidates |

### What the Trie looks like

Words `cat`, `car`, `cab`, `cart`, `dog` — blue nodes are prefixes, green nodes end a word (★).

```mermaid
graph TD
    R(("root")) --> C(("c"))
    R --> D(("d"))
    C --> CA(("ca"))
    CA --> CAT(("cat ★"))
    CA --> CAR(("car ★"))
    CA --> CAB(("cab ★"))
    CAR --> CART(("cart ★"))
    D --> DO(("do"))
    DO --> DOG(("dog ★"))

    style R fill:#e5e7eb,stroke:#374151
    style C fill:#dbeafe,stroke:#2563eb
    style D fill:#dbeafe,stroke:#2563eb
    style CA fill:#bfdbfe,stroke:#1d4ed8,stroke-width:3px
    style DO fill:#dbeafe,stroke:#2563eb
    style CAT fill:#dcfce7,stroke:#16a34a
    style CAR fill:#dcfce7,stroke:#16a34a
    style CAB fill:#dcfce7,stroke:#16a34a
    style CART fill:#dcfce7,stroke:#16a34a
    style DOG fill:#dcfce7,stroke:#16a34a
```

Typing `ca` walks 2 edges to the highlighted node; every candidate (`cat`, `car`, `cab`, `cart`)
lies in its subtree. The hash table then stores **separate** statistics for `(ca, car)`,
`(c, car)`, `(car, car)` and so on.

---

## 📐 5. Ranking formula

For candidate word `w` under prefix `p`, with `m = shown(p,w)` and `r = picked(p,w)`:

```
rate(p,w)  = ( r + α·μ0(p,w) ) / ( m + α )                     ← exploit
bonus(p,w) = c · sqrt( ln(max(1, N(p))) / ( m + α ) )          ← explore
score(p,w) = rate + bonus                                      always finite
```

```mermaid
flowchart LR
    A["picked r"] --> RATE
    B["shown m"] --> RATE
    P["prior μ0<br/>(borrowed)"] --> RATE["rate<br/>(r + α·μ0) / (m + α)"]
    N["N(p)<br/>impressions for prefix"] --> BONUS
    B --> BONUS["bonus<br/>c·√(ln N / (m+α))"]
    RATE --> S(("score"))
    BONUS --> S
    style RATE fill:#dbeafe,stroke:#2563eb
    style BONUS fill:#fef3c7,stroke:#d97706
    style S fill:#dcfce7,stroke:#16a34a,stroke-width:2px
```

| Symbol | Meaning |
|---|---|
| `N(p)` | (decayed) number of impressions shown for prefix `p` |
| `c` | exploration strength — how adventurous the system is |
| `α` | prior strength, in "virtual impressions" |

### Worked example (prefix `ca`, show k = 2, c = √2, N = 21, no prior)

| Word | Shown | Picked | Pick-rate | Bonus | **Score** | Popularity shows | UCB-Trie shows |
|---|---|---|---|---|---|---|---|
| cat | 10 | 6 | 0.60 | 0.78 | **1.38** | ✔ | — |
| car | 10 | 5 | 0.50 | 0.78 | **1.28** | ✔ | ✔ |
| cab | 1 | 1 | 1.00 | 2.47 | **3.47** | never | ✔ |

Popularity shows *cat, car* forever. UCB-Trie notices *cab* was picked the one time it was shown and
tests it again. If users keep picking it, it stays; if not, its bonus shrinks and *cat* returns.
(This exact example is a unit test in all three languages.)

---

## 🧬 6. Borrowing from parent prefixes (the key idea)

Per-prefix statistics create a **cold-start** problem: a short prefix like `c` has many words with
no data yet. UCB-Trie solves this with the Trie's own shape — a thin context **borrows** a starting
estimate from its parent prefix, then from the word's global statistics, then from a default rate.

```mermaid
flowchart BT
    R0["🎯 base rate r0<br/>e.g. 0.05"]
    G["🌍 global stats of 'car'<br/>all prefixes pooled"]
    PC["👆 context ('c', car)<br/>parent prefix"]
    CC["✍️ context ('ca', car)<br/>being scored"]
    R0 -- "shrinks toward" --> G
    G -- "shrinks toward" --> PC
    PC -- "shrinks toward" --> CC
    style CC fill:#bfdbfe,stroke:#1d4ed8,stroke-width:2px
    style PC fill:#dbeafe,stroke:#2563eb
    style G fill:#ede9fe,stroke:#7c3aed
    style R0 fill:#f3f4f6,stroke:#6b7280
```

```
μ_global(w) = ( picked_g + α·r0 ) / ( shown_g + α )
μ0(p,w)     = ( picked(parent(p),w) + α·μ_global(w) ) / ( shown(parent(p),w) + α )
```

* **`depth D`** (default 1) is how many parent prefixes are consulted. `D = 0` uses only global
  stats; `D = -1` turns borrowing off (prior = `r0`).
* A missing record at any level simply contributes `r = m = 0` — **no allocation during lookup**.
* As soon as a prefix collects its own evidence (`m ≫ α`) the borrowed estimate fades out.

> 🔑 This only works because a Trie has parent–child prefixes — a hash table or flat list has no
> "parent prefix" to borrow from. That is what makes the Trie **essential**, not just convenient.

---

## ⏳ 7. Lazy decay

The clock is **logical**: `now` = number of queries processed, so every run is reproducible.
Each record stores its last update time and is decayed **only when it is touched**:

```
gamma  = 0.5 ^ (1 / half_life)          e.g. half_life = 500 queries
factor = gamma ^ (now − last_update)
shown *= factor;  picked *= factor;  last_update = now
```

```mermaid
flowchart LR
    A["Record touched<br/>at time now"] --> B{"now > last_t ?"}
    B -- "no" --> Z["leave as is<br/>(zero elapsed / time reversal)"]
    B -- "yes" --> C["factor = γ^(now − last_t)"]
    C --> D["shown ×= factor<br/>picked ×= factor"]
    D --> E{"value < 1e-12 ?"}
    E -- "yes" --> F["set to 0<br/>(underflow)"]
    E -- "no" --> G["last_t = now"]
    F --> G
    style C fill:#fef3c7,stroke:#d97706
    style D fill:#fef3c7,stroke:#d97706
```

The same rule applies to context records, global word stats and prefix exposure `N(p)`. The program
**never scans the whole Trie** to "age" data. With decay, `N(p)` stays bounded, so the exploration
bonus never reaches zero — intentional, because tastes keep drifting.

---

## 🔁 8. Feedback events

```mermaid
sequenceDiagram
    autonumber
    actor User
    participant App as Menu / App
    participant UT as UCB-Trie
    participant HT as Hash table

    User->>App: types prefix "ca"
    App->>UT: suggest("ca", k)
    UT->>HT: lookup stats (never allocates)
    HT-->>UT: shown / picked or none
    UT-->>App: top-k words
    UT->>HT: shown += 1 for each displayed word
    App-->>User: show suggestions

    alt clicks a suggestion
        User->>App: picks "car"
        App->>UT: record_click("ca", "car")
        UT->>HT: picked += 1
    else types a word that was not shown
        User->>App: types "cafe"
        App->>UT: record_typed("ca", "cafe")
        UT->>HT: shown += 1, picked += 1
    else skips
        User->>App: presses Enter
        Note over UT,HT: no reward recorded
    end
```

| Event | shown | picked |
|---|---|---|
| Candidate displayed | +1 for that (prefix, word) | – |
| User clicks a displayed candidate | – | +1 |
| User selects nothing | – | – |
| User types a full word that was not shown | +1 | +1 |

✅ Only *displayed* candidates count as shown (never the ones merely scanned), and impressions are
added **after** the slate is fixed. Every event also updates the word's global statistics.
Ties are broken by a **seeded random key** — fair across the alphabet, yet reproducible.

---

## ⚙️ 9. Algorithms

### `suggest(prefix, k)`

```mermaid
flowchart TD
    A(["suggest(prefix, k)"]) --> B{"k > 0 and<br/>prefix valid?"}
    B -- "no" --> X1["return INVALID"]
    B -- "yes" --> C["walk Trie to node p — O(L)"]
    C --> D{"p found?"}
    D -- "no" --> X2["return NOT_FOUND<br/>'No suggestions'"]
    D -- "yes" --> E["now = ++clock<br/>decay N(p)"]
    E --> F["DFS over every word w below p"]
    F --> G["prior = borrow(parent → global → r0)<br/>score = rate + bonus"]
    G --> H{"heap size < k?"}
    H -- "yes" --> I["heap push"]
    H -- "no" --> J{"score beats<br/>heap root?"}
    J -- "yes" --> K["replace min"]
    J -- "no" --> L["discard"]
    I --> M{"more words?"}
    K --> M
    L --> M
    M -- "yes" --> F
    M -- "no" --> N["heap sort → descending"]
    N --> O["for each shown word:<br/>shown += 1 (create record)"]
    O --> P["N(p) += count"]
    P --> Q(["return suggestions"])

    style A fill:#dbeafe,stroke:#2563eb
    style Q fill:#dcfce7,stroke:#16a34a
    style X1 fill:#fee2e2,stroke:#dc2626
    style X2 fill:#fee2e2,stroke:#dc2626
```

### `insert` and `delete`

```mermaid
flowchart LR
    subgraph INS ["insert(word) — O(L)"]
        direction TB
        I1["validate a–z"] --> I2["walk / create nodes"]
        I2 --> I3{"already a word?"}
        I3 -- "yes" --> I4["DUPLICATE"]
        I3 -- "no" --> I5["mark end<br/>new word_id (never reused)"]
    end
    subgraph DEL ["delete(word) — O(L)"]
        direction TB
        D1["walk to node"] --> D2{"is a word?"}
        D2 -- "no" --> D3["NOT_FOUND"]
        D2 -- "yes" --> D4["clear marker"]
        D4 --> D5["free childless nodes<br/>back toward root"]
        D5 --> D6["remove its stats records"]
    end
```

---

## ⏱️ 10. Time complexity

`L` = length of word/prefix · `M` = words under the prefix · `k` = suggestions · `H` = hash lookup (O(1) expected) · `D` = prior depth

| Operation | What it does | Time |
|---|---|---|
| `insert(word)` | Create missing nodes, mark the word end, assign a fresh word id | **O(L)** |
| `search(word)` | Walk the letters, check the word-end marker | **O(L)** |
| `delete(word)` | Clear the marker, free unused nodes, remove its statistics | **O(L)** + table scan |
| `suggest(prefix, k)` | Reach prefix node, score every word below, top-k heap, sort, count impressions | **O(L + M·(D+1)·H + M log k)** |
| `record_click(prefix, word)` | Reward a displayed suggestion | **O(L + H)** |
| `record_typed(prefix, word)` | Word typed without being shown: shown + picked | **O(L + H)** |
| decay (lazy) | Reduce old counts only when a record is accessed | **O(1)** per record |

---

## 🛡️ 11. Edge cases handled

| Case | Behaviour |
|---|---|
| Empty Trie / unknown prefix | "No suggestions" message, no crash |
| Duplicate insert | Reported as already present, no second copy |
| Delete missing word | "Not found" message |
| Invalid input | Uppercase is folded to lowercase; other non a–z characters, empty or over-long (> 64) strings are rejected |
| `k ≤ 0` / `k > matches` | Rejected / returns all available matches |
| Word never shown | Uses the borrowed estimate — no division by zero |
| Click on a word that was not displayed | Rejected; recorded as *typed* instead |
| Deleted then re-inserted word | Gets a new word id, so stale statistics never attach to it |
| Memory failure (C) | Every `malloc` is checked; all memory freed on exit (verified with `leaks`) |

---

## 📂 12. Repository layout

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

### How the modules fit together (same in all three languages)

```mermaid
flowchart TD
    MAIN["🖥️ main<br/>menu program"] --> UCB
    MAIN --> SIM["📊 simulator"]
    SIM --> UCB["🧠 ucb_trie<br/>scoring · borrowing · decay · events"]
    UCB --> TRIE["🌳 trie"]
    UCB --> TABLE["#️⃣ stats_table"]
    UCB --> HEAP["⛰️ heap"]
    UCB --> RNG["🎲 rng<br/>xorshift32"]
    SIM --> RNG
    TESTS["✅ tests"] --> UCB
    TESTS --> SIM
    style UCB fill:#fef3c7,stroke:#d97706,stroke-width:2px
```

All three versions use the same xorshift32 random generator, the same insertion order and the same
floating-point formulas, so the simulator prints the **same quality numbers** in every language for
the same settings (only the timing differs).

---

## 🚀 13. Build and run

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

---

## 🖥️ 14. The menu-driven program

```
=========== UCB-Trie Autocomplete ===========
 1. Insert word                 5. Show statistics for a prefix
 2. Delete word                 6. Load dictionary from file
 3. Search word                 7. Run simulation (UCB-Trie vs popularity)
 4. Type a prefix -> get k suggestions -> click one / type a word / skip
 8. Settings (k, c, alpha, depth, half-life, r0, seed)   0. Exit
=============================================
```

### What happens in option 4

```mermaid
flowchart TD
    A(["Option 4"]) --> B["enter prefix"]
    B --> C{"valid a–z?"}
    C -- "no" --> C1["'Invalid prefix'"]
    C -- "yes" --> D["show top-k suggestions<br/>(or 'No suggestions')"]
    D --> E{"your answer"}
    E -- "a number 1..k" --> F["✅ record_click"]
    E -- "a word" --> G{"starts with<br/>the prefix?"}
    G -- "no" --> G1["nothing recorded"]
    G -- "yes" --> H{"was it shown?"}
    H -- "yes" --> F
    H -- "no" --> I{"in dictionary?"}
    I -- "no" --> J["insert it<br/>(new word discovered)"]
    I -- "yes" --> K["✍️ record_typed"]
    J --> K
    E -- "Enter" --> L["⏭️ no selection"]
    style F fill:#dcfce7,stroke:#16a34a
    style K fill:#dcfce7,stroke:#16a34a
    style J fill:#fef3c7,stroke:#d97706
```

### 🎬 Live demo script

1. Load `data/dictionary.txt` (or pass it on the command line).
2. Option 4 → type `ca` several times and pick `car`.
3. Option 5 → `ca` to see shown / picked / prior / rate / bonus / score change.
4. Option 4 → `ca` → type `cafe` (not in the dictionary) a few times and watch it rise.
5. Option 7 → compare against a popularity-only Trie.

---

## 📊 15. How we show it works — the simulator

Option 7 runs a built-in simulator with users whose preferences are known (Zipf-distributed over 80
words). Halfway through, the preferences are reshuffled — a **trend shift**. All four systems see
the **same query stream**.

```mermaid
flowchart TD
    S(["seed"]) --> W["Zipf preferences<br/>phase 1 and phase 2"]
    W --> Q["Generate query stream<br/>target word + prefix length 1–3"]
    Q --> SYS

    subgraph SYS ["Same stream → 4 systems"]
        direction LR
        P1["Popularity Trie"]
        P2["UCB-Trie<br/>no borrowing"]
        P3["UCB-Trie<br/>no decay"]
        P4["UCB-Trie<br/>full"]
    end

    SYS --> U{"Position-biased user<br/>examines slot i with p = 1.0, 0.7, 0.5, 0.35 …"}
    U -- "sees target" --> CL["click"]
    U -- "target not shown" --> TY["types word (p = 0.6)"]
    CL --> M["📈 Metrics"]
    TY --> M
    M --> M1["Hit@k · MRR"]
    M --> M2["Short-prefix Hit@k"]
    M --> M3["Before / after shift · Recovery"]
    M --> M4["µs per query · memory"]
```

| Compared systems | What it isolates |
|---|---|
| 1. Popularity-ranked Trie | conventional exploitation (baseline) |
| 2. UCB-Trie without borrowing | value of the prefix-hierarchical prior |
| 3. UCB-Trie without decay | value of forgetting old evidence |
| 4. **Full UCB-Trie** | the complete design |

### Sample run (default settings, 20 000 queries, shift at 10 000, seed 42)

| System | Hit@k | MRR | Short | Before | After |
|---|---|---|---|---|---|
| Popularity Trie | 0.8523 | 0.6775 | 0.7810 | 0.8755 | 0.8291 |
| UCB-Trie (no borrowing) | 0.8142 | 0.6852 | 0.7246 | 0.8222 | 0.8062 |
| UCB-Trie (no decay) | 0.8308 | 0.6766 | 0.7494 | 0.8337 | 0.8279 |
| UCB-Trie (full) | 0.8139 | 0.6850 | 0.7240 | 0.8214 | 0.8065 |

**Reading the numbers honestly:** in this workload popularity has the best overall Hit@k, because
60 % of users type the word they want, which feeds popularity directly. UCB-Trie drops far less at
the trend shift (−0.015 vs −0.046) and has a slightly higher MRR. Lower exploration (`c = 0.1`)
narrows the gap and puts full UCB-Trie ahead after the shift. These are hypotheses to be tested
with the simulator — try different `c`, half-life and seeds from the Settings menu.

---

## 🎛️ 16. Default settings

| Setting | Default | Meaning |
|---|---|---|
| `k` | 5 | suggestions shown |
| `c` | 0.5 | exploration strength |
| `alpha` | 2.0 | prior strength (virtual impressions) |
| `depth` | 1 | parent prefixes consulted (−1 = no borrowing) |
| `half_life` | 500 | queries after which evidence counts half (0 = no decay) |
| `r0` | 0.05 | default pick-rate |
| `seed` | 42 | seed for tie-breaking and the simulator |

---

## 🔭 17. Scope

Out of scope for now: Unicode and multi-word queries, saving to disk, and speed-ups that skip parts
of the Trie (safe upper-bound pruning is a possible research extension). The score is a
UCB-*inspired* heuristic for a slate of k suggestions; the classical UCB1 regret guarantee is not
claimed.

### Comparison with a normal autocomplete Trie

| Feature | Normal autocomplete Trie | UCB-Trie |
|---|---|---|
| Ranking | Fixed popularity count | Learned pick-rate + exploration bonus |
| New / rare words | Stay hidden (feedback loop) | Get a controlled chance to be shown |
| Changing trends | Slow — old counts dominate | Adapts via decay |
| Context | One number per word | Statistics per (prefix, word) |
| Cold start for short prefixes | Not addressed | Borrowing from parent prefixes |
| Learns from users | Usually offline / batch | Online, after every query |

## 📚 References

1. P. Auer, N. Cesa-Bianchi, P. Fischer. "Finite-time Analysis of the Multiarmed Bandit Problem." *Machine Learning*, 2002.
2. L. Kocsis, C. Szepesvári. "Bandit Based Monte-Carlo Planning." *ECML*, 2006.
3. A. Garivier, E. Moulines. "On Upper-Confidence Bound Policies for Switching Bandit Problems." *ALT*, 2011.
4. Y. Yue, S. A. Hong, C. Guestrin. "Hierarchical Exploration for Accelerating Contextual Bandits." *ICML*, 2012.
5. "Query Completion Using Bandits for Engines Aggregation." arXiv:1709.04095.
6. "Counterfactual Learning To Rank for Utility-Maximizing Query Autocompletion." arXiv:2204.10936.
7. E. Fredkin. "Trie Memory." *Communications of the ACM*, 1960.

---

<div align="center">

Made for **1BAI303 Data Structures and Applications** · Capstone AAT

</div>
