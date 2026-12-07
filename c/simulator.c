/*
 * simulator.c - compares four systems on the same simulated traffic:
 *   1. Popularity-ranked Trie        (rank by global pick count, no decay)
 *   2. UCB-Trie without borrowing    (prior = r0 only)
 *   3. UCB-Trie without decay        (half-life = 0)
 *   4. Full UCB-Trie
 *
 * Users want words with Zipf-distributed preferences; at `drift_at` the
 * preferences are reshuffled (trend shift). Each query picks a target and a
 * prefix of length 1-3. Position-biased click model: slot i is examined
 * with probability EXAM[i]; a user who does not find the word types it in
 * full with probability P_TYPE.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ucb_trie.h"

static const char *SIM_WORDS[] = {
    "cat", "car", "cab", "card", "care", "cart", "case", "cash", "cast", "castle",
    "catch", "cable", "cabin", "camel", "camera", "camp", "candle", "candy", "cap", "capital",
    "captain", "carbon", "carpet", "carrot", "cafe", "cell", "center", "chair", "chalk", "change",
    "channel", "chart", "cheese", "chess", "child", "circle", "city", "class", "clean", "clock",
    "cloud", "coat", "code", "coffee", "coin", "data", "date", "day", "deal", "debug",
    "deep", "desk", "dog", "door", "dream", "game", "garden", "gate", "gift", "glass",
    "graph", "green", "map", "mark", "memory", "page", "paper", "path", "point", "search",
    "sort", "stack", "start", "table", "text", "tree", "trie", "seed", "sea", "seat"
};
#define N_SIM_WORDS ((int)(sizeof(SIM_WORDS) / sizeof(SIM_WORDS[0])))

static const double EXAM[] = { 1.0, 0.7, 0.5, 0.35, 0.25, 0.18, 0.13, 0.1 };
#define N_EXAM ((int)(sizeof(EXAM) / sizeof(EXAM[0])))
#define P_TYPE 0.6

static const char *SYSTEM_NAMES[4] = {
    "Popularity Trie", "UCB-Trie (no borrowing)", "UCB-Trie (no decay)", "UCB-Trie (full)"
};

static void shuffle(int *perm, int n, uint32_t *rng)
{
    for (int i = 0; i < n; i++) perm[i] = i;
    for (int i = n - 1; i > 0; i--) {
        int j = (int)(rng_next(rng) % (uint32_t)(i + 1));
        int t = perm[i]; perm[i] = perm[j]; perm[j] = t;
    }
}

static double window_mean(const long *prefix_sum, int a, int b)
{
    return (b > a) ? (double)(prefix_sum[b] - prefix_sum[a]) / (double)(b - a) : 0.0;
}

int run_simulation(const UCBConfig *base, int n_queries, int drift_at, SimResult out[4])
{
    const int nw = N_SIM_WORDS;
    if (n_queries <= 0) return UCB_ERR_INVALID;
    if (drift_at < 0 || drift_at > n_queries) drift_at = n_queries / 2;

    int *target = (int *)malloc(sizeof(int) * (size_t)n_queries);
    int *plen   = (int *)malloc(sizeof(int) * (size_t)n_queries);
    long *psum  = (long *)malloc(sizeof(long) * (size_t)(n_queries + 1));
    int perm1[N_SIM_WORDS], perm2[N_SIM_WORDS];
    double cum[N_SIM_WORDS];
    if (!target || !plen || !psum) { free(target); free(plen); free(psum); return UCB_ERR_NOMEM; }

    /* ---- the query stream: identical for every system ---- */
    uint32_t ws;
    rng_seed(&ws, base->seed ^ 0xA5A5A5A5u);
    shuffle(perm1, nw, &ws);
    shuffle(perm2, nw, &ws);
    double total = 0.0;
    for (int r = 0; r < nw; r++) { total += 1.0 / (double)(r + 1); cum[r] = total; }

    for (int q = 0; q < n_queries; q++) {
        const int *perm = (q < drift_at) ? perm1 : perm2;
        double x = rng_double(&ws) * total;
        int r = 0;
        while (r < nw - 1 && cum[r] <= x) r++;
        target[q] = perm[r];
        int len = (int)strlen(SIM_WORDS[target[q]]);
        int maxl = len < 3 ? len : 3;
        plen[q] = 1 + (int)(rng_next(&ws) % (uint32_t)maxl);
    }

    /* ---- run each system on the same stream ---- */
    for (int sys = 0; sys < 4; sys++) {
        UCBConfig cfg = *base;
        cfg.policy = POLICY_UCB;
        if (sys == 0) { cfg.policy = POLICY_POPULARITY; cfg.half_life = 0; }
        if (sys == 1) cfg.depth = -1;
        if (sys == 2) cfg.half_life = 0;

        UCBTrie u;
        if (ucb_create(&u, &cfg) != UCB_OK) { free(target); free(plen); free(psum); return UCB_ERR_NOMEM; }
        for (int i = 0; i < nw; i++) ucb_insert(&u, SIM_WORDS[i]);

        uint32_t ur;
        rng_seed(&ur, base->seed ^ 0x5BD1E995u);
        long hits = 0, short_hits = 0, short_n = 0;
        double rr = 0.0;
        psum[0] = 0;

        clock_t t0 = clock();
        for (int q = 0; q < n_queries; q++) {
            const char *word = SIM_WORDS[target[q]];
            char prefix[MAX_WORD_LEN + 1];
            memcpy(prefix, word, (size_t)plen[q]);
            prefix[plen[q]] = '\0';

            SuggestionList list;
            ucb_suggest(&u, prefix, cfg.k, &list);
            int pos = -1;
            for (int i = 0; i < list.count; i++)
                if (strcmp(list.items[i].word->word, word) == 0) { pos = i; break; }
            ucb_free_suggestions(&list);

            double u1 = rng_double(&ur), u2 = rng_double(&ur);
            int hit = pos >= 0;
            if (hit) {
                rr += 1.0 / (double)(pos + 1);
                double ex = pos < N_EXAM ? EXAM[pos] : EXAM[N_EXAM - 1];
                if (u1 < ex || u2 < P_TYPE) ucb_record_click(&u, prefix, word);
            } else if (u2 < P_TYPE) {
                ucb_record_typed(&u, prefix, word);
            }
            hits += hit;
            if (plen[q] <= 2) { short_n++; short_hits += hit; }
            psum[q + 1] = psum[q] + hit;
        }
        clock_t t1 = clock();

        SimResult *res = &out[sys];
        res->name         = SYSTEM_NAMES[sys];
        res->hit_at_k     = (double)hits / n_queries;
        res->mrr          = rr / n_queries;
        res->short_hit    = short_n ? (double)short_hits / short_n : 0.0;
        res->hit_before   = window_mean(psum, 0, drift_at);
        res->hit_after    = window_mean(psum, drift_at, n_queries);
        res->us_per_query = 1e6 * (double)(t1 - t0) / CLOCKS_PER_SEC / n_queries;
        res->records      = u.table.count;
        res->bytes        = u.trie.n_nodes * sizeof(TrieNode)
                          + u.table.count * sizeof(Entry)
                          + u.table.nbuckets * sizeof(Entry *);

        /* recovery: first window of 500 queries after the shift whose hit
         * rate reaches 90% of the last 1000 queries before it */
        res->recovery = -1;
        if (drift_at > 0 && drift_at < n_queries) {
            int w0 = drift_at > 1000 ? drift_at - 1000 : 0;
            double target_rate = 0.9 * window_mean(psum, w0, drift_at);
            const int R = 500;
            for (int t = drift_at; t + R <= n_queries; t++) {
                if (window_mean(psum, t, t + R) >= target_rate) { res->recovery = t - drift_at; break; }
            }
        }
        ucb_destroy(&u);
    }
    free(target); free(plen); free(psum);
    return UCB_OK;
}

void print_simulation(const UCBConfig *base, int n_queries, int drift_at, const SimResult r[4])
{
    printf("\nSimulation: %d words, %d queries, trend shift at query %d\n",
           N_SIM_WORDS, n_queries, drift_at);
    printf("k=%d  c=%.2f  alpha=%.2f  depth=%d  half-life=%.0f  r0=%.3f  seed=%u\n\n",
           base->k, base->c, base->alpha, base->depth, base->half_life, base->r0, (unsigned)base->seed);
    printf("%-24s %7s %7s %7s %7s %7s %9s %9s %8s %9s\n",
           "System", "Hit@k", "MRR", "Short", "Before", "After", "Recovery", "us/query", "Records", "Bytes");
    for (int i = 0; i < 4; i++) {
        char rec[16];
        if (r[i].recovery < 0) snprintf(rec, sizeof rec, "never");
        else snprintf(rec, sizeof rec, "%ld", r[i].recovery);
        printf("%-24s %7.4f %7.4f %7.4f %7.4f %7.4f %9s %9.2f %8zu %9zu\n",
               r[i].name, r[i].hit_at_k, r[i].mrr, r[i].short_hit, r[i].hit_before,
               r[i].hit_after, rec, r[i].us_per_query, r[i].records, r[i].bytes);
    }
    printf("\nHit@k = target among the k suggestions; Short = Hit@k for 1-2 letter prefixes;\n"
           "Before/After = Hit@k before/after the trend shift; Recovery = queries after the\n"
           "shift until a 500-query window reaches 90%% of the pre-shift Hit@k.\n");
}
