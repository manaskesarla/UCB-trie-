// tests.cpp - unit tests for the C++ implementation. Run: make test
#include <cmath>
#include <cstdio>
#include <string>
#include "heap.hpp"
#include "simulator.hpp"
#include "stats_table.hpp"
#include "trie.hpp"
#include "ucb_trie.hpp"

using namespace ucb;

static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

static void test_trie() {
    Trie t;
    CHECK(t.insert("car") == Status::Ok);
    CHECK(t.insert("cart") == Status::Ok);
    CHECK(t.insert("cat") == Status::Ok);
    CHECK(t.insert("car") == Status::Duplicate);
    CHECK(t.insert("") == Status::Invalid);
    CHECK(t.insert("c4r") == Status::Invalid);
    CHECK(t.insert(std::string(80, 'a')) == Status::Invalid);
    CHECK(t.insert("CAB") == Status::Ok);
    CHECK(t.contains("cab"));
    CHECK(t.n_words() == 4);
    CHECK(!t.contains("ca") && t.find_node("ca") != nullptr);

    unsigned old_id = t.find_node("car")->word_id;
    CHECK(t.remove("car") == Status::Ok);
    CHECK(!t.contains("car") && t.contains("cart"));
    CHECK(t.remove("car") == Status::NotFound);
    CHECK(t.remove("cat") == Status::Ok);
    CHECK(t.find_node("cat") == nullptr);
    CHECK(t.insert("car") == Status::Ok);
    CHECK(t.find_node("car")->word_id != old_id);

    std::size_t before = t.n_nodes();
    t.insert("dog");
    t.remove("dog");
    CHECK(t.n_nodes() == before);
}

static void test_heap() {
    MinHeap h(3);
    double scores[] = {0.5, 2.0, 1.0, 3.0, 0.1, 2.5};
    for (uint32_t i = 0; i < 6; i++) h.offer({nullptr, scores[i], i});
    auto out = h.sort_desc();
    CHECK(out.size() == 3 && out[0].score == 3.0 && out[1].score == 2.5 && out[2].score == 2.0);
    CHECK(h.size() == 0);
    CHECK(item_less({nullptr, 1.0, 5}, {nullptr, 1.0, 9}));
    MinHeap h1(1);
    h1.offer({nullptr, 1.0, 1});
    h1.offer({nullptr, 4.0, 1});
    CHECK(h1.size() == 1 && h1.top().score == 4.0);
    MinHeap h0(0);
    h0.offer({nullptr, 1.0, 1});
    CHECK(h0.size() == 0);
}

static void test_table() {
    StatsTable t(8);
    CHECK(t.find(1, 2) == nullptr && t.count() == 0);
    for (unsigned p = 0; p < 50; p++)
        for (unsigned w = 0; w < 20; w++) CHECK(t.get_or_create(p, w, 0) != nullptr);
    CHECK(t.count() == 1000);
    CHECK(t.nbuckets() >= 1000 / 0.75);
    Entry *e = t.find(7, 3);
    CHECK(e && e->prefix_id == 7 && e->word_id == 3);
    CHECK(t.get_or_create(7, 3, 0) == e);
    CHECK(t.remove_word(3) == 50);
    CHECK(t.find(7, 3) == nullptr && t.count() == 950);
}

static void test_decay() {
    Stats s{8.0, 4.0, 0};
    double g = std::pow(0.5, 1.0 / 100.0);
    decay(s, 0, g);
    CHECK(s.shown == 8.0);
    decay(s, 100, g);
    CHECK(near(s.shown, 4.0, 1e-9) && near(s.picked, 2.0, 1e-9));
    decay(s, 50, g);
    CHECK(s.last_t == 100);
    decay(s, 100100, g);
    CHECK(s.shown == 0.0 && s.picked == 0.0);
}

static void test_scoring() {
    Config cfg;
    UCBTrie u(cfg);
    for (const char *w : {"cat", "car", "cab"}) u.insert(w);
    TrieNode *p = u.trie().find_node("ca");
    ScoreBreakdown b;
    u.score(p, u.trie().find_node("cab"), &b);
    CHECK(near(b.prior, cfg.r0, 1e-12) && near(b.score, cfg.r0, 1e-12));

    Config ex = cfg;
    ex.c = std::sqrt(2.0); ex.alpha = 1e-9; ex.depth = -1; ex.half_life = 0;
    u.set_config(ex);
    const char *words[3] = {"cat", "car", "cab"};
    double shown[3] = {10, 10, 1}, picked[3] = {6, 5, 1}, expect[3] = {1.38, 1.28, 3.47};
    for (int i = 0; i < 3; i++) {
        Entry *e = u.table().get_or_create(p->node_id, u.trie().find_node(words[i])->word_id, 0);
        e->s.shown = shown[i];
        e->s.picked = picked[i];
    }
    p->exposure.shown = 21;
    for (int i = 0; i < 3; i++) CHECK(near(u.score(p, u.trie().find_node(words[i])), expect[i], 0.01));
    std::vector<Suggestion> slate;
    CHECK(u.suggest("ca", 2, slate) == Status::Ok);
    CHECK(slate.size() == 2 && slate[0].word->word == "cab" && slate[1].word->word == "cat");
}

static void test_borrowing_and_events() {
    Config cfg;
    cfg.half_life = 0;
    UCBTrie u(cfg);
    for (const char *w : {"cat", "car", "cart"}) u.insert(w);
    std::vector<Suggestion> slate;
    CHECK(u.suggest("ca", 0, slate) == Status::Invalid);
    CHECK(u.suggest("zz", 3, slate) == Status::NotFound);
    CHECK(u.suggest("ca", 10, slate) == Status::Ok && slate.size() == 3);
    CHECK(u.record_click("ca", "cat") == Status::Ok);
    CHECK(u.record_click("car", "cart") == Status::NotDisplayed);
    CHECK(u.record_click("ca", "dog") == Status::NotCandidate);
    CHECK(u.record_typed("car", "cart") == Status::Ok);
    Entry *e = u.table().find(u.trie().find_node("car")->node_id, u.trie().find_node("cart")->word_id);
    CHECK(e && e->s.shown == 1.0 && e->s.picked == 1.0);

    for (int i = 0; i < 20; i++) {
        u.suggest("c", 3, slate);
        CHECK(u.record_click("c", "car") == Status::Ok);
    }
    TrieNode *ca = u.trie().find_node("ca");
    double prior_car = u.prior(ca, u.trie().find_node("car"));
    double prior_cat = u.prior(ca, u.trie().find_node("cat"));
    CHECK(prior_car > 0.5 && prior_car > prior_cat);
    Config nb = u.config();
    nb.depth = -1;
    u.set_config(nb);
    CHECK(near(u.prior(ca, u.trie().find_node("car")), nb.r0, 1e-12));

    std::size_t before = u.table().count();
    CHECK(u.remove("car") == Status::Ok);
    CHECK(u.table().count() < before);
    CHECK(u.remove("car") == Status::NotFound);
}

static void test_simulation() {
    Config cfg;
    auto a = run_simulation(cfg, 2000, 1000);
    auto b = run_simulation(cfg, 2000, 1000);
    for (const auto &r : a) CHECK(r.hit_at_k >= 0.0 && r.hit_at_k <= 1.0);
    CHECK(a[3].hit_at_k == b[3].hit_at_k);
}

int main() {
    test_trie();
    test_heap();
    test_table();
    test_decay();
    test_scoring();
    test_borrowing_and_events();
    test_simulation();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
