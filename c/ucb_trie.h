/*
 * ucb_trie.h - UCB-Trie: an adaptive autocomplete data structure.
 *
 * Three hand-written data structures (no library containers):
 *   - Trie        (trie.c)        prefix lookup + prefix hierarchy
 *   - Hash table  (stats_table.c) statistics per (prefix, word), separate chaining
 *   - Min-heap    (heap.c)        top-k selection in O(M log k)
 * Scoring, borrowing, lazy decay and feedback events live in ucb.c.
 */
#ifndef UCB_TRIE_H
#define UCB_TRIE_H

#include <stddef.h>
#include <stdint.h>

#define ALPHABET      26
#define MAX_WORD_LEN  64

/* ---------- status codes ---------- */
enum {
    UCB_OK                =  0,
    UCB_ERR_INVALID       = -1,  /* bad characters, empty / too long, k <= 0 */
    UCB_ERR_NOMEM         = -2,  /* malloc failed                            */
    UCB_ERR_DUPLICATE     = -3,  /* word already present                     */
    UCB_ERR_NOT_FOUND     = -4,  /* word / prefix not in the Trie            */
    UCB_ERR_NOT_CANDIDATE = -5,  /* word does not start with the prefix      */
    UCB_ERR_NOT_DISPLAYED = -6   /* click on a word that was never shown     */
};

const char *ucb_strerror(int code);

/* ---------- statistics record (decayed counts) ---------- */
typedef struct Stats {
    double shown;   /* times shown (impressions)     */
    double picked;  /* times picked (clicks / typed) */
    long   last_t;  /* logical time of last update   */
} Stats;

/* ---------- 1. Trie ---------- */
typedef struct TrieNode {
    struct TrieNode *child[ALPHABET];
    struct TrieNode *parent;     /* used for borrowing from the parent prefix */
    unsigned  node_id;           /* never reused                               */
    int       n_children;
    int       is_word;
    unsigned  word_id;           /* valid when is_word; never reused          */
    char     *word;              /* stored string when is_word                */
    Stats     global;            /* word stats over all prefixes (terminal)   */
    Stats     exposure;          /* N(p): impressions for this prefix context */
} TrieNode;

typedef struct Trie {
    TrieNode *root;
    unsigned  next_node_id;
    unsigned  next_word_id;
    size_t    n_words;
    size_t    n_nodes;
} Trie;

int       normalize_word(const char *in, char *out);   /* UCB_OK or UCB_ERR_INVALID */
int       trie_init(Trie *t);
void      trie_free(Trie *t);
int       trie_insert(Trie *t, const char *w, TrieNode **out);
TrieNode *trie_find_node(const Trie *t, const char *prefix);
int       trie_contains(const Trie *t, const char *w);
int       trie_delete(Trie *t, const char *w, unsigned *deleted_word_id);

/* ---------- 2. Hash table with separate chaining ---------- */
typedef struct Entry {
    unsigned prefix_id, word_id;   /* key */
    Stats    s;
    struct Entry *next;
} Entry;

typedef struct StatsTable {
    Entry  **bucket;
    size_t   nbuckets;
    size_t   count;
} StatsTable;

int    table_init(StatsTable *t, size_t nbuckets);
void   table_free(StatsTable *t);
Entry *table_find(const StatsTable *t, unsigned pid, unsigned wid);   /* never allocates */
Entry *table_get_or_create(StatsTable *t, unsigned pid, unsigned wid, long now);
size_t table_remove_word(StatsTable *t, unsigned wid);

/* ---------- 3. Min-heap of size k ---------- */
typedef struct HeapItem {
    TrieNode *word;
    double    score;
    uint32_t  tie;        /* seeded random tie-break key */
} HeapItem;

typedef struct Heap {
    HeapItem *a;
    int size, k;
} Heap;

int      heap_init(Heap *h, int k);
void     heap_free(Heap *h);
int      heap_item_less(const HeapItem *x, const HeapItem *y);
void     heap_push(Heap *h, HeapItem it);
void     heap_replace_min(Heap *h, HeapItem it);
HeapItem heap_pop_min(Heap *h);
void     heap_offer(Heap *h, HeapItem it);              /* keep the best k */
int      heap_sort_desc(Heap *h, HeapItem *out);        /* empties the heap */

/* ---------- random numbers (xorshift32, identical in C / C++ / Python) ---------- */
uint32_t rng_next(uint32_t *state);
double   rng_double(uint32_t *state);                   /* in [0, 1) */
void     rng_seed(uint32_t *state, uint32_t seed);

/* ---------- 4. UCB-Trie ---------- */
typedef enum { POLICY_UCB = 0, POLICY_POPULARITY = 1 } Policy;

typedef struct UCBConfig {
    int      k;           /* suggestions shown                         */
    double   c;           /* exploration strength                      */
    double   alpha;       /* prior strength (virtual impressions) > 0  */
    int      depth;       /* parent prefixes to borrow from; -1 = none */
    double   half_life;   /* in queries; 0 = no decay                  */
    double   r0;          /* default pick-rate                         */
    uint32_t seed;        /* tie-break / simulator seed                */
    Policy   policy;
} UCBConfig;

typedef struct UCBTrie {
    Trie       trie;
    StatsTable table;
    UCBConfig  cfg;
    double     gamma;     /* decay per query = 0.5^(1/half_life) */
    long       clock;     /* logical query clock                 */
    uint32_t   rng;
    long       n_queries, n_clicks, n_typed;
} UCBTrie;

typedef struct Suggestion {
    TrieNode *word;
    double    score;
} Suggestion;

typedef struct SuggestionList {
    Suggestion *items;
    int         count;
} SuggestionList;

typedef struct ScoreBreakdown {
    double shown, picked, prior, rate, bonus, score;
} ScoreBreakdown;

void   ucb_default_config(UCBConfig *cfg);
int    ucb_create(UCBTrie *u, const UCBConfig *cfg);
void   ucb_destroy(UCBTrie *u);
void   ucb_set_config(UCBTrie *u, const UCBConfig *cfg);
int    ucb_insert(UCBTrie *u, const char *word);
int    ucb_delete(UCBTrie *u, const char *word);
int    ucb_contains(const UCBTrie *u, const char *word);
int    ucb_suggest(UCBTrie *u, const char *prefix, int k, SuggestionList *out);
void   ucb_free_suggestions(SuggestionList *list);
int    ucb_record_click(UCBTrie *u, const char *prefix, const char *word);
int    ucb_record_typed(UCBTrie *u, const char *prefix, const char *word);
void   ucb_decay(Stats *s, long now, double gamma);
double ucb_prior(UCBTrie *u, TrieNode *p, TrieNode *w);
double ucb_score(UCBTrie *u, TrieNode *p, TrieNode *w, ScoreBreakdown *out);

/* ---------- 5. Simulator ---------- */
typedef struct SimResult {
    const char *name;
    double hit_at_k, mrr, short_hit;
    double hit_before, hit_after;
    long   recovery;          /* queries after the shift; -1 = not recovered */
    double us_per_query;
    size_t records, bytes;
} SimResult;

int  run_simulation(const UCBConfig *base, int n_queries, int drift_at, SimResult out[4]);
void print_simulation(const UCBConfig *base, int n_queries, int drift_at, const SimResult r[4]);

#endif /* UCB_TRIE_H */
