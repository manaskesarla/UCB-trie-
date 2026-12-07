// ucb_trie.cpp - scoring, borrowing, decay, suggest and feedback events.
#include "ucb_trie.hpp"
#include <algorithm>
#include <cmath>

namespace ucb {

void decay(Stats &s, long now, double gamma) {
    if (now <= s.last_t) return;                // zero elapsed or time reversal
    if (gamma < 1.0) {
        double f = std::pow(gamma, static_cast<double>(now - s.last_t));
        s.shown *= f;
        s.picked *= f;
        if (s.shown < 1e-12) s.shown = 0.0;     // underflow -> negligible
        if (s.picked < 1e-12) s.picked = 0.0;
    }
    s.last_t = now;
}

UCBTrie::UCBTrie(const Config &cfg) : table_(64), cfg_(cfg), rng_(cfg.seed) {
    set_config(cfg);
}

void UCBTrie::set_config(const Config &cfg) {
    if (cfg.seed != cfg_.seed) rng_.reseed(cfg.seed);
    cfg_ = cfg;
    gamma_ = cfg.half_life > 0 ? std::pow(0.5, 1.0 / cfg.half_life) : 1.0;
}

Status UCBTrie::insert(const std::string &word) {
    TrieNode *n = nullptr;
    Status rc = trie_.insert(word, &n);
    if (rc == Status::Ok) n->global.last_t = clock_;
    return rc;
}

Status UCBTrie::remove(const std::string &word) {
    unsigned wid = 0;
    Status rc = trie_.remove(word, &wid);
    if (rc == Status::Ok) table_.remove_word(wid);
    return rc;
}

// r0 -> global(w) -> ancestors of p (up to depth), farthest ancestor first.
double UCBTrie::prior(TrieNode *p, TrieNode *w) {
    const double A = cfg_.alpha;
    if (cfg_.depth < 0) return cfg_.r0;          // borrowing switched off

    decay(w->global, clock_, gamma_);
    double mu = (w->global.picked + A * cfg_.r0) / (w->global.shown + A);

    std::vector<TrieNode *> anc;
    for (TrieNode *q = p->parent; q && q->parent && static_cast<int>(anc.size()) < cfg_.depth;
         q = q->parent)
        anc.push_back(q);                        // skip the empty root prefix
    for (auto it = anc.rbegin(); it != anc.rend(); ++it) {
        if (Entry *e = table_.find((*it)->node_id, w->word_id)) {
            decay(e->s, clock_, gamma_);
            mu = (e->s.picked + A * mu) / (e->s.shown + A);
        }
    }
    return mu;
}

double UCBTrie::score(TrieNode *p, TrieNode *w, ScoreBreakdown *out) {
    ScoreBreakdown b;
    if (cfg_.policy == Policy::Popularity) {
        decay(w->global, clock_, gamma_);
        b.shown = w->global.shown;
        b.picked = w->global.picked;
        b.score = w->global.picked;
        if (out) *out = b;
        return b.score;
    }
    const double A = cfg_.alpha;
    b.prior = prior(p, w);
    if (Entry *e = table_.find(p->node_id, w->word_id)) {
        decay(e->s, clock_, gamma_);
        b.shown = e->s.shown;
        b.picked = e->s.picked;
    }
    decay(p->exposure, clock_, gamma_);
    b.rate = (b.picked + A * b.prior) / (b.shown + A);
    b.bonus = cfg_.c * std::sqrt(std::log(std::fmax(1.0, p->exposure.shown)) / (b.shown + A));
    b.score = b.rate + b.bonus;
    if (out) *out = b;
    return b.score;
}

void UCBTrie::collect(TrieNode *n, TrieNode *p, MinHeap &h) {
    if (!n) return;
    if (n->is_word) {
        HeapItem it;
        it.word = n;
        it.score = score(p, n);
        it.tie = rng_.next();
        h.offer(it);
    }
    for (auto &c : n->child) collect(c.get(), p, h);
}

Status UCBTrie::suggest(const std::string &prefix, int k, std::vector<Suggestion> &out) {
    out.clear();
    if (k <= 0) return Status::Invalid;
    auto pre = normalize_word(prefix);
    if (!pre) return Status::Invalid;
    TrieNode *p = trie_.find_node(*pre);
    if (!p) return Status::NotFound;

    long now = ++clock_;
    ++n_queries_;
    decay(p->exposure, now, gamma_);

    MinHeap h(k);
    collect(p, p, h);
    std::vector<HeapItem> ranked = h.sort_desc();

    // only AFTER the slate is fixed: count the impressions
    for (const HeapItem &it : ranked) {
        TrieNode *w = it.word;
        out.push_back({w, it.score});
        Entry *e = table_.get_or_create(p->node_id, w->word_id, now);
        decay(e->s, now, gamma_);
        e->s.shown += 1.0;
        decay(w->global, now, gamma_);
        w->global.shown += 1.0;
    }
    p->exposure.shown += static_cast<double>(out.size());
    return Status::Ok;
}

Status UCBTrie::resolve(const std::string &prefix, const std::string &word,
                        TrieNode *&p, TrieNode *&w) {
    auto pb = normalize_word(prefix), wb = normalize_word(word);
    if (!pb || !wb) return Status::Invalid;
    if (wb->compare(0, pb->size(), *pb) != 0) return Status::NotCandidate;
    p = trie_.find_node(*pb);
    w = trie_.find_node(*wb);
    if (!p || !w || !w->is_word) return Status::NotFound;
    return Status::Ok;
}

// User clicked a displayed suggestion: +1 picked.
Status UCBTrie::record_click(const std::string &prefix, const std::string &word) {
    TrieNode *p = nullptr, *w = nullptr;
    Status rc = resolve(prefix, word, p, w);
    if (rc != Status::Ok) return rc;
    Entry *e = table_.find(p->node_id, w->word_id);
    if (!e) return Status::NotDisplayed;
    decay(e->s, clock_, gamma_);
    if (e->s.shown <= 0.0) return Status::NotDisplayed;
    e->s.picked = std::fmin(e->s.picked + 1.0, e->s.shown);      // picked <= shown
    decay(w->global, clock_, gamma_);
    w->global.picked = std::fmin(w->global.picked + 1.0, w->global.shown);
    ++n_clicks_;
    return Status::Ok;
}

// User typed a full word that was not shown: +1 shown and +1 picked.
Status UCBTrie::record_typed(const std::string &prefix, const std::string &word) {
    TrieNode *p = nullptr, *w = nullptr;
    Status rc = resolve(prefix, word, p, w);
    if (rc != Status::Ok) return rc;
    Entry *e = table_.get_or_create(p->node_id, w->word_id, clock_);
    decay(e->s, clock_, gamma_);
    e->s.shown += 1.0;
    e->s.picked += 1.0;
    decay(w->global, clock_, gamma_);
    w->global.shown += 1.0;
    w->global.picked += 1.0;
    decay(p->exposure, clock_, gamma_);
    p->exposure.shown += 1.0;
    ++n_typed_;
    return Status::Ok;
}

}  // namespace ucb
