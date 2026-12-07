/*
 * ucb.c - UCB scoring, prefix-hierarchical borrowing, lazy decay,
 *         suggest(prefix, k) and the feedback events.
 *
 *   rate  = (picked + alpha * prior) / (shown + alpha)               exploit
 *   bonus = c * sqrt( ln(max(1, N(p))) / (shown + alpha) )           explore
 *   prior : parent prefix context -> word's global stats -> r0
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ucb_trie.h"

const char *ucb_strerror(int code)
{
    switch (code) {
    case UCB_OK:                return "ok";
    case UCB_ERR_INVALID:       return "invalid input (use letters a-z, 1-64 characters)";
    case UCB_ERR_NOMEM:         return "out of memory";
    case UCB_ERR_DUPLICATE:     return "already present";
    case UCB_ERR_NOT_FOUND:     return "not found";
    case UCB_ERR_NOT_CANDIDATE: return "word does not start with the prefix";
    case UCB_ERR_NOT_DISPLAYED: return "word was not displayed for this prefix";
    default:                    return "unknown error";
    }
}

/* ---------- xorshift32: same sequence in C, C++ and Python ---------- */
uint32_t rng_next(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

double rng_double(uint32_t *s)
{
    return (double)rng_next(s) / 4294967296.0;
}

void rng_seed(uint32_t *s, uint32_t seed)
{
    *s = seed ? seed : 0x2545F491u;
}

/* ---------- configuration ---------- */
void ucb_default_config(UCBConfig *cfg)
{
    cfg->k         = 5;
    cfg->c         = 0.5;
    cfg->alpha     = 2.0;
    cfg->depth     = 1;
    cfg->half_life = 500.0;
    cfg->r0        = 0.05;
    cfg->seed      = 42;
    cfg->policy    = POLICY_UCB;
}

void ucb_set_config(UCBTrie *u, const UCBConfig *cfg)
{
    if (cfg->seed != u->cfg.seed) rng_seed(&u->rng, cfg->seed);
    u->cfg = *cfg;
    u->gamma = (cfg->half_life > 0) ? pow(0.5, 1.0 / cfg->half_life) : 1.0;
}

int ucb_create(UCBTrie *u, const UCBConfig *cfg)
{
    memset(u, 0, sizeof(*u));
    if (trie_init(&u->trie) != UCB_OK) return UCB_ERR_NOMEM;
    if (table_init(&u->table, 64) != UCB_OK) { trie_free(&u->trie); return UCB_ERR_NOMEM; }
    u->cfg = *cfg;
    rng_seed(&u->rng, cfg->seed);
    ucb_set_config(u, cfg);
    return UCB_OK;
}

void ucb_destroy(UCBTrie *u)
{
    table_free(&u->table);
    trie_free(&u->trie);
}

/* ---------- lazy decay: O(1), only when a record is touched ---------- */
void ucb_decay(Stats *s, long now, double gamma)
{
    if (now <= s->last_t) return;          /* zero elapsed or time reversal */
    if (gamma < 1.0) {
        double f = pow(gamma, (double)(now - s->last_t));
        s->shown  *= f;
        s->picked *= f;
        if (s->shown  < 1e-12) s->shown  = 0.0;   /* underflow -> negligible */
        if (s->picked < 1e-12) s->picked = 0.0;
    }
    s->last_t = now;
}

/* ---------- dictionary operations ---------- */
int ucb_insert(UCBTrie *u, const char *word)
{
    TrieNode *n = NULL;
    int rc = trie_insert(&u->trie, word, &n);
    if (rc == UCB_OK) n->global.last_t = u->clock;
    return rc;
}

int ucb_delete(UCBTrie *u, const char *word)
{
    unsigned wid = 0;
    int rc = trie_delete(&u->trie, word, &wid);
    if (rc == UCB_OK) table_remove_word(&u->table, wid);
    return rc;
}

int ucb_contains(const UCBTrie *u, const char *word)
{
    return trie_contains(&u->trie, word);
}

/* ---------- prior: r0 -> global(w) -> ancestors of p (up to depth) ---------- */
double ucb_prior(UCBTrie *u, TrieNode *p, TrieNode *w)
{
    const double A = u->cfg.alpha;
    if (u->cfg.depth < 0) return u->cfg.r0;           /* borrowing switched off */

    ucb_decay(&w->global, u->clock, u->gamma);
    double mu = (w->global.picked + A * u->cfg.r0) / (w->global.shown + A);

    TrieNode *anc[MAX_WORD_LEN + 1];
    int n = 0;
    for (TrieNode *q = p->parent; q && q->parent && n < u->cfg.depth; q = q->parent)
        anc[n++] = q;                                 /* skip the empty root prefix */

    for (int i = n - 1; i >= 0; i--) {                /* farthest ancestor first */
        Entry *e = table_find(&u->table, anc[i]->node_id, w->word_id);
        if (e) {
            ucb_decay(&e->s, u->clock, u->gamma);
            mu = (e->s.picked + A * mu) / (e->s.shown + A);
        }
    }
    return mu;
}

/* ---------- score of word w in prefix context p (finite even when unseen) ---------- */
double ucb_score(UCBTrie *u, TrieNode *p, TrieNode *w, ScoreBreakdown *out)
{
    ScoreBreakdown b;
    memset(&b, 0, sizeof(b));

    if (u->cfg.policy == POLICY_POPULARITY) {
        ucb_decay(&w->global, u->clock, u->gamma);
        b.shown  = w->global.shown;
        b.picked = w->global.picked;
        b.score  = w->global.picked;
        if (out) *out = b;
        return b.score;
    }

    const double A = u->cfg.alpha;
    b.prior = ucb_prior(u, p, w);
    Entry *e = table_find(&u->table, p->node_id, w->word_id);
    if (e) {
        ucb_decay(&e->s, u->clock, u->gamma);
        b.shown  = e->s.shown;
        b.picked = e->s.picked;
    }
    ucb_decay(&p->exposure, u->clock, u->gamma);
    b.rate  = (b.picked + A * b.prior) / (b.shown + A);
    b.bonus = u->cfg.c * sqrt(log(fmax(1.0, p->exposure.shown)) / (b.shown + A));
    b.score = b.rate + b.bonus;
    if (out) *out = b;
    return b.score;
}

/* ---------- suggest(prefix, k) ---------- */
static void collect(UCBTrie *u, TrieNode *n, TrieNode *p, Heap *h)
{
    if (!n) return;
    if (n->is_word) {
        HeapItem it;
        it.word  = n;
        it.score = ucb_score(u, p, n, NULL);
        it.tie   = rng_next(&u->rng);
        heap_offer(h, it);
    }
    for (int c = 0; c < ALPHABET; c++)
        collect(u, n->child[c], p, h);
}

int ucb_suggest(UCBTrie *u, const char *prefix, int k, SuggestionList *out)
{
    out->items = NULL;
    out->count = 0;
    if (k <= 0) return UCB_ERR_INVALID;

    char buf[MAX_WORD_LEN + 1];
    if (normalize_word(prefix, buf) != UCB_OK) return UCB_ERR_INVALID;
    TrieNode *p = trie_find_node(&u->trie, buf);
    if (!p) return UCB_ERR_NOT_FOUND;

    long now = ++u->clock;
    u->n_queries++;
    ucb_decay(&p->exposure, now, u->gamma);

    Heap h;
    if (heap_init(&h, k) != UCB_OK) return UCB_ERR_NOMEM;
    collect(u, p, p, &h);

    HeapItem *sorted = (HeapItem *)malloc(sizeof(HeapItem) * (size_t)(h.size > 0 ? h.size : 1));
    out->items = (Suggestion *)malloc(sizeof(Suggestion) * (size_t)(h.size > 0 ? h.size : 1));
    if (!sorted || !out->items) {
        free(sorted); free(out->items); out->items = NULL; heap_free(&h);
        return UCB_ERR_NOMEM;
    }
    int n = heap_sort_desc(&h, sorted);
    heap_free(&h);

    /* only AFTER the slate is fixed: count the impressions */
    for (int i = 0; i < n; i++) {
        TrieNode *w = sorted[i].word;
        out->items[i].word  = w;
        out->items[i].score = sorted[i].score;
        Entry *e = table_get_or_create(&u->table, p->node_id, w->word_id, now);
        if (e) {
            ucb_decay(&e->s, now, u->gamma);
            e->s.shown += 1.0;
        }
        ucb_decay(&w->global, now, u->gamma);
        w->global.shown += 1.0;
    }
    p->exposure.shown += (double)n;
    out->count = n;
    free(sorted);
    return UCB_OK;
}

void ucb_free_suggestions(SuggestionList *list)
{
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

/* ---------- feedback events ---------- */
static int resolve(UCBTrie *u, const char *prefix, const char *word,
                   TrieNode **pn, TrieNode **wn)
{
    char pb[MAX_WORD_LEN + 1], wb[MAX_WORD_LEN + 1];
    if (normalize_word(prefix, pb) != UCB_OK || normalize_word(word, wb) != UCB_OK)
        return UCB_ERR_INVALID;
    if (strncmp(wb, pb, strlen(pb)) != 0) return UCB_ERR_NOT_CANDIDATE;
    *pn = trie_find_node(&u->trie, pb);
    *wn = trie_find_node(&u->trie, wb);
    if (!*pn || !*wn || !(*wn)->is_word) return UCB_ERR_NOT_FOUND;
    return UCB_OK;
}

/* User clicked a displayed suggestion: +1 picked. */
int ucb_record_click(UCBTrie *u, const char *prefix, const char *word)
{
    TrieNode *p, *w;
    int rc = resolve(u, prefix, word, &p, &w);
    if (rc != UCB_OK) return rc;

    Entry *e = table_find(&u->table, p->node_id, w->word_id);
    if (!e) return UCB_ERR_NOT_DISPLAYED;
    ucb_decay(&e->s, u->clock, u->gamma);
    if (e->s.shown <= 0.0) return UCB_ERR_NOT_DISPLAYED;

    e->s.picked = fmin(e->s.picked + 1.0, e->s.shown);        /* picked <= shown */
    ucb_decay(&w->global, u->clock, u->gamma);
    w->global.picked = fmin(w->global.picked + 1.0, w->global.shown);
    u->n_clicks++;
    return UCB_OK;
}

/* User typed a full word that was not shown: +1 shown and +1 picked. */
int ucb_record_typed(UCBTrie *u, const char *prefix, const char *word)
{
    TrieNode *p, *w;
    int rc = resolve(u, prefix, word, &p, &w);
    if (rc != UCB_OK) return rc;

    Entry *e = table_get_or_create(&u->table, p->node_id, w->word_id, u->clock);
    if (!e) return UCB_ERR_NOMEM;
    ucb_decay(&e->s, u->clock, u->gamma);
    e->s.shown  += 1.0;
    e->s.picked += 1.0;
    ucb_decay(&w->global, u->clock, u->gamma);
    w->global.shown  += 1.0;
    w->global.picked += 1.0;
    ucb_decay(&p->exposure, u->clock, u->gamma);
    p->exposure.shown += 1.0;
    u->n_typed++;
    return UCB_OK;
}
