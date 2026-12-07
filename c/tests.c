/*
 * tests.c - unit tests for the C implementation.  Run: make test
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ucb_trie.h"

static int failures = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define NEAR(a, b, tol) (fabs((a) - (b)) <= (tol))

static void test_trie(void)
{
    Trie t;
    CHECK(trie_init(&t) == UCB_OK);
    CHECK(trie_insert(&t, "car", NULL) == UCB_OK);
    CHECK(trie_insert(&t, "cart", NULL) == UCB_OK);
    CHECK(trie_insert(&t, "cat", NULL) == UCB_OK);
    CHECK(trie_insert(&t, "car", NULL) == UCB_ERR_DUPLICATE);
    CHECK(trie_insert(&t, "", NULL) == UCB_ERR_INVALID);
    CHECK(trie_insert(&t, "c4r", NULL) == UCB_ERR_INVALID);
    CHECK(trie_insert(&t, "CAB", NULL) == UCB_OK);          /* folded to lowercase */
    CHECK(trie_contains(&t, "cab"));
    char longw[100];
    memset(longw, 'a', 80); longw[80] = '\0';
    CHECK(trie_insert(&t, longw, NULL) == UCB_ERR_INVALID);
    CHECK(t.n_words == 4);
    CHECK(trie_contains(&t, "car") && trie_contains(&t, "cart"));
    CHECK(!trie_contains(&t, "ca"));                        /* prefix, not a word */
    CHECK(trie_find_node(&t, "ca") != NULL);

    unsigned old_id = trie_find_node(&t, "car")->word_id;
    CHECK(trie_delete(&t, "car", NULL) == UCB_OK);          /* prefix of "cart" */
    CHECK(!trie_contains(&t, "car") && trie_contains(&t, "cart"));
    CHECK(trie_delete(&t, "car", NULL) == UCB_ERR_NOT_FOUND);
    CHECK(trie_delete(&t, "cat", NULL) == UCB_OK);          /* sibling stays */
    CHECK(trie_contains(&t, "cart") && trie_find_node(&t, "cat") == NULL);
    CHECK(trie_insert(&t, "car", NULL) == UCB_OK);
    CHECK(trie_find_node(&t, "car")->word_id != old_id);    /* ids never reused */

    size_t nodes_before = t.n_nodes;
    CHECK(trie_insert(&t, "dog", NULL) == UCB_OK);
    CHECK(trie_delete(&t, "dog", NULL) == UCB_OK);
    CHECK(t.n_nodes == nodes_before);                       /* unused nodes freed */
    trie_free(&t);
}

static void test_heap(void)
{
    Heap h;
    HeapItem out[8];
    CHECK(heap_init(&h, 3) == UCB_OK);
    double scores[] = { 0.5, 2.0, 1.0, 3.0, 0.1, 2.5 };
    for (int i = 0; i < 6; i++) {
        HeapItem it = { NULL, scores[i], (uint32_t)i };
        heap_offer(&h, it);
    }
    CHECK(h.size == 3);
    int n = heap_sort_desc(&h, out);
    CHECK(n == 3 && out[0].score == 3.0 && out[1].score == 2.5 && out[2].score == 2.0);
    CHECK(h.size == 0);

    /* ties are broken by the tie key */
    HeapItem a = { NULL, 1.0, 5 }, b = { NULL, 1.0, 9 };
    CHECK(heap_item_less(&a, &b) && !heap_item_less(&b, &a));
    heap_free(&h);

    CHECK(heap_init(&h, 1) == UCB_OK);
    HeapItem x = { NULL, 1.0, 1 }, y = { NULL, 4.0, 1 };
    heap_offer(&h, x); heap_offer(&h, y);
    CHECK(h.size == 1 && h.a[0].score == 4.0);
    heap_free(&h);
}

static void test_table(void)
{
    StatsTable t;
    CHECK(table_init(&t, 8) == UCB_OK);
    CHECK(table_find(&t, 1, 2) == NULL);
    CHECK(t.count == 0);                                    /* lookup never allocates */
    for (unsigned p = 0; p < 50; p++)
        for (unsigned w = 0; w < 20; w++)
            CHECK(table_get_or_create(&t, p, w, 0) != NULL);
    CHECK(t.count == 1000);
    CHECK(t.nbuckets >= 1000 / 0.75);                       /* resized */
    Entry *e = table_find(&t, 7, 3);
    CHECK(e && e->prefix_id == 7 && e->word_id == 3);
    CHECK(table_get_or_create(&t, 7, 3, 0) == e);           /* no duplicate */
    CHECK(table_remove_word(&t, 3) == 50);
    CHECK(table_find(&t, 7, 3) == NULL && t.count == 950);
    table_free(&t);
}

static void test_decay(void)
{
    Stats s = { 8.0, 4.0, 0 };
    double gamma = pow(0.5, 1.0 / 100.0);
    ucb_decay(&s, 0, gamma);
    CHECK(s.shown == 8.0);                                  /* zero elapsed */
    ucb_decay(&s, 100, gamma);
    CHECK(NEAR(s.shown, 4.0, 1e-9) && NEAR(s.picked, 2.0, 1e-9));
    ucb_decay(&s, 50, gamma);                               /* time reversal ignored */
    CHECK(NEAR(s.shown, 4.0, 1e-9) && s.last_t == 100);
    ucb_decay(&s, 100 + 100000, gamma);                     /* underflow -> 0 */
    CHECK(s.shown == 0.0 && s.picked == 0.0);
    Stats z = { 3.0, 1.0, 0 };
    ucb_decay(&z, 1000, 1.0);                               /* no decay */
    CHECK(z.shown == 3.0 && z.last_t == 1000);
}

static void test_scoring(void)
{
    UCBConfig cfg;
    UCBTrie u;
    ucb_default_config(&cfg);
    CHECK(ucb_create(&u, &cfg) == UCB_OK);
    ucb_insert(&u, "cat"); ucb_insert(&u, "car"); ucb_insert(&u, "cab");

    /* fully cold: prior = r0, N(p) = 0 so bonus = 0, score = r0 */
    TrieNode *p = trie_find_node(&u.trie, "ca");
    TrieNode *w = trie_find_node(&u.trie, "cab");
    ScoreBreakdown b;
    ucb_score(&u, p, w, &b);
    CHECK(NEAR(b.prior, cfg.r0, 1e-12) && NEAR(b.score, cfg.r0, 1e-12));

    /* proposal worked example: c = sqrt(2), N = 21, (almost) no prior */
    cfg.c = sqrt(2.0); cfg.alpha = 1e-9; cfg.depth = -1; cfg.half_life = 0;
    ucb_set_config(&u, &cfg);
    const char *words[3] = { "cat", "car", "cab" };
    double shown[3] = { 10, 10, 1 }, picked[3] = { 6, 5, 1 }, expect[3] = { 1.38, 1.28, 3.47 };
    for (int i = 0; i < 3; i++) {
        TrieNode *wn = trie_find_node(&u.trie, words[i]);
        Entry *e = table_get_or_create(&u.table, p->node_id, wn->word_id, 0);
        e->s.shown = shown[i]; e->s.picked = picked[i];
    }
    p->exposure.shown = 21;
    for (int i = 0; i < 3; i++) {
        double s = ucb_score(&u, p, trie_find_node(&u.trie, words[i]), NULL);
        CHECK(NEAR(s, expect[i], 0.01));
    }
    SuggestionList list;
    CHECK(ucb_suggest(&u, "ca", 2, &list) == UCB_OK);
    CHECK(list.count == 2 && strcmp(list.items[0].word->word, "cab") == 0
          && strcmp(list.items[1].word->word, "cat") == 0);
    ucb_free_suggestions(&list);
    ucb_destroy(&u);
}

static void test_borrowing_and_events(void)
{
    UCBConfig cfg;
    UCBTrie u;
    ucb_default_config(&cfg);
    cfg.half_life = 0;
    CHECK(ucb_create(&u, &cfg) == UCB_OK);
    ucb_insert(&u, "cat"); ucb_insert(&u, "car"); ucb_insert(&u, "cart");

    SuggestionList list;
    CHECK(ucb_suggest(&u, "ca", 0, &list) == UCB_ERR_INVALID);
    CHECK(ucb_suggest(&u, "zz", 3, &list) == UCB_ERR_NOT_FOUND);
    CHECK(ucb_suggest(&u, "ca", 10, &list) == UCB_OK && list.count == 3);   /* k > matches */
    ucb_free_suggestions(&list);

    CHECK(ucb_record_click(&u, "ca", "cat") == UCB_OK);
    CHECK(ucb_record_click(&u, "car", "cart") == UCB_ERR_NOT_DISPLAYED);
    CHECK(ucb_record_click(&u, "ca", "dog") == UCB_ERR_NOT_CANDIDATE);
    CHECK(ucb_record_typed(&u, "car", "cart") == UCB_OK);
    Entry *e = table_find(&u.table, trie_find_node(&u.trie, "car")->node_id,
                          trie_find_node(&u.trie, "cart")->word_id);
    CHECK(e && e->s.shown == 1.0 && e->s.picked == 1.0);

    /* parent context "c" has strong evidence for "car": a cold "ca" borrows it */
    for (int i = 0; i < 20; i++) {
        CHECK(ucb_suggest(&u, "c", 3, &list) == UCB_OK);
        ucb_free_suggestions(&list);
        CHECK(ucb_record_click(&u, "c", "car") == UCB_OK);
    }
    TrieNode *ca = trie_find_node(&u.trie, "ca");
    double prior_car = ucb_prior(&u, ca, trie_find_node(&u.trie, "car"));
    double prior_cat = ucb_prior(&u, ca, trie_find_node(&u.trie, "cat"));
    CHECK(prior_car > 0.5 && prior_car > prior_cat);

    UCBConfig nb = u.cfg; nb.depth = -1; ucb_set_config(&u, &nb);
    CHECK(NEAR(ucb_prior(&u, ca, trie_find_node(&u.trie, "car")), nb.r0, 1e-12));

    size_t before = u.table.count;
    CHECK(ucb_delete(&u, "car") == UCB_OK);
    CHECK(u.table.count < before);                          /* its records are gone */
    CHECK(ucb_delete(&u, "car") == UCB_ERR_NOT_FOUND);
    ucb_destroy(&u);
}

static void test_simulation_runs(void)
{
    UCBConfig cfg;
    SimResult r[4];
    ucb_default_config(&cfg);
    CHECK(run_simulation(&cfg, 2000, 1000, r) == UCB_OK);
    for (int i = 0; i < 4; i++) CHECK(r[i].hit_at_k >= 0.0 && r[i].hit_at_k <= 1.0);
    SimResult r2[4];
    run_simulation(&cfg, 2000, 1000, r2);
    CHECK(r[3].hit_at_k == r2[3].hit_at_k);                 /* reproducible */
}

int main(void)
{
    test_trie();
    test_heap();
    test_table();
    test_decay();
    test_scoring();
    test_borrowing_and_events();
    test_simulation_runs();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
