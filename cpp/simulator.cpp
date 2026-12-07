// simulator.cpp - compares four systems on the same simulated traffic:
//   1. Popularity-ranked Trie        (rank by global pick count, no decay)
//   2. UCB-Trie without borrowing    (prior = r0 only)
//   3. UCB-Trie without decay        (half-life = 0)
//   4. Full UCB-Trie
// Zipf user preferences, reshuffled at drift_at (trend shift); prefixes of
// length 1-3; position-biased click model. Same algorithm and random numbers
// as the C and Python versions.
#include "simulator.hpp"
#include <chrono>
#include <utility>
#include <cstdio>
#include <vector>

namespace ucb {

static const char *SIM_WORDS[] = {
    "cat", "car", "cab", "card", "care", "cart", "case", "cash", "cast", "castle",
    "catch", "cable", "cabin", "camel", "camera", "camp", "candle", "candy", "cap", "capital",
    "captain", "carbon", "carpet", "carrot", "cafe", "cell", "center", "chair", "chalk", "change",
    "channel", "chart", "cheese", "chess", "child", "circle", "city", "class", "clean", "clock",
    "cloud", "coat", "code", "coffee", "coin", "data", "date", "day", "deal", "debug",
    "deep", "desk", "dog", "door", "dream", "game", "garden", "gate", "gift", "glass",
    "graph", "green", "map", "mark", "memory", "page", "paper", "path", "point", "search",
    "sort", "stack", "start", "table", "text", "tree", "trie", "seed", "sea", "seat"};
static constexpr int N_SIM_WORDS = static_cast<int>(sizeof(SIM_WORDS) / sizeof(SIM_WORDS[0]));
static const double EXAM[] = {1.0, 0.7, 0.5, 0.35, 0.25, 0.18, 0.13, 0.1};
static constexpr int N_EXAM = static_cast<int>(sizeof(EXAM) / sizeof(EXAM[0]));
static constexpr double P_TYPE = 0.6;
static const char *SYSTEM_NAMES[4] = {"Popularity Trie", "UCB-Trie (no borrowing)",
                                      "UCB-Trie (no decay)", "UCB-Trie (full)"};

static std::vector<int> shuffle(int n, Rng &rng) {
    std::vector<int> perm(static_cast<std::size_t>(n));
    for (int i = 0; i < n; i++) perm[i] = i;
    for (int i = n - 1; i > 0; i--) {
        int j = static_cast<int>(rng.next() % static_cast<uint32_t>(i + 1));
        std::swap(perm[i], perm[j]);
    }
    return perm;
}

static double window_mean(const std::vector<long> &psum, int a, int b) {
    return b > a ? static_cast<double>(psum[b] - psum[a]) / (b - a) : 0.0;
}

std::array<SimResult, 4> run_simulation(const Config &base, int n_queries, int drift_at) {
    std::array<SimResult, 4> out{};
    const int nw = N_SIM_WORDS;
    if (n_queries <= 0) return out;
    if (drift_at < 0 || drift_at > n_queries) drift_at = n_queries / 2;

    // ---- the query stream: identical for every system ----
    Rng ws(base.seed ^ 0xA5A5A5A5u);
    std::vector<int> perm1 = shuffle(nw, ws), perm2 = shuffle(nw, ws);
    std::vector<double> cum(static_cast<std::size_t>(nw));
    double total = 0.0;
    for (int r = 0; r < nw; r++) { total += 1.0 / static_cast<double>(r + 1); cum[r] = total; }

    std::vector<int> target(static_cast<std::size_t>(n_queries)), plen(static_cast<std::size_t>(n_queries));
    for (int q = 0; q < n_queries; q++) {
        const std::vector<int> &perm = q < drift_at ? perm1 : perm2;
        double x = ws.uniform() * total;
        int r = 0;
        while (r < nw - 1 && cum[r] <= x) r++;
        target[q] = perm[r];
        int len = static_cast<int>(std::string(SIM_WORDS[target[q]]).size());
        int maxl = len < 3 ? len : 3;
        plen[q] = 1 + static_cast<int>(ws.next() % static_cast<uint32_t>(maxl));
    }

    // ---- run each system on the same stream ----
    std::vector<long> psum(static_cast<std::size_t>(n_queries) + 1);
    for (int sys = 0; sys < 4; sys++) {
        Config cfg = base;
        cfg.policy = Policy::UCB;
        if (sys == 0) { cfg.policy = Policy::Popularity; cfg.half_life = 0; }
        if (sys == 1) cfg.depth = -1;
        if (sys == 2) cfg.half_life = 0;

        UCBTrie u(cfg);
        for (const char *w : SIM_WORDS) u.insert(w);
        Rng ur(base.seed ^ 0x5BD1E995u);
        long hits = 0, short_hits = 0, short_n = 0;
        double rr = 0.0;
        psum[0] = 0;
        std::vector<Suggestion> slate;

        auto t0 = std::chrono::steady_clock::now();
        for (int q = 0; q < n_queries; q++) {
            const std::string word = SIM_WORDS[target[q]];
            const std::string prefix = word.substr(0, static_cast<std::size_t>(plen[q]));
            u.suggest(prefix, cfg.k, slate);
            int pos = -1;
            for (std::size_t i = 0; i < slate.size(); i++)
                if (slate[i].word->word == word) { pos = static_cast<int>(i); break; }

            double u1 = ur.uniform(), u2 = ur.uniform();
            int hit = pos >= 0;
            if (hit) {
                rr += 1.0 / static_cast<double>(pos + 1);
                double ex = pos < N_EXAM ? EXAM[pos] : EXAM[N_EXAM - 1];
                if (u1 < ex || u2 < P_TYPE) u.record_click(prefix, word);
            } else if (u2 < P_TYPE) {
                u.record_typed(prefix, word);
            }
            hits += hit;
            if (plen[q] <= 2) { short_n++; short_hits += hit; }
            psum[q + 1] = psum[q] + hit;
        }
        auto t1 = std::chrono::steady_clock::now();

        SimResult &res = out[sys];
        res.name = SYSTEM_NAMES[sys];
        res.hit_at_k = static_cast<double>(hits) / n_queries;
        res.mrr = rr / n_queries;
        res.short_hit = short_n ? static_cast<double>(short_hits) / short_n : 0.0;
        res.hit_before = window_mean(psum, 0, drift_at);
        res.hit_after = window_mean(psum, drift_at, n_queries);
        res.us_per_query =
            std::chrono::duration<double, std::micro>(t1 - t0).count() / n_queries;
        res.records = u.table().count();
        res.bytes = u.trie().n_nodes() * sizeof(TrieNode) + u.table().count() * sizeof(Entry) +
                    u.table().nbuckets() * sizeof(std::unique_ptr<Entry>);

        res.recovery = -1;
        if (drift_at > 0 && drift_at < n_queries) {
            int w0 = drift_at > 1000 ? drift_at - 1000 : 0;
            double target_rate = 0.9 * window_mean(psum, w0, drift_at);
            const int R = 500;
            for (int t = drift_at; t + R <= n_queries; t++) {
                if (window_mean(psum, t, t + R) >= target_rate) { res.recovery = t - drift_at; break; }
            }
        }
    }
    return out;
}

void print_simulation(const Config &base, int n_queries, int drift_at,
                      const std::array<SimResult, 4> &r) {
    std::printf("\nSimulation: %d words, %d queries, trend shift at query %d\n",
                N_SIM_WORDS, n_queries, drift_at);
    std::printf("k=%d  c=%.2f  alpha=%.2f  depth=%d  half-life=%.0f  r0=%.3f  seed=%u\n\n",
                base.k, base.c, base.alpha, base.depth, base.half_life, base.r0,
                static_cast<unsigned>(base.seed));
    std::printf("%-24s %7s %7s %7s %7s %7s %9s %9s %8s %9s\n", "System", "Hit@k", "MRR", "Short",
                "Before", "After", "Recovery", "us/query", "Records", "Bytes");
    for (const SimResult &s : r) {
        std::string rec = s.recovery < 0 ? "never" : std::to_string(s.recovery);
        std::printf("%-24s %7.4f %7.4f %7.4f %7.4f %7.4f %9s %9.2f %8zu %9zu\n", s.name.c_str(),
                    s.hit_at_k, s.mrr, s.short_hit, s.hit_before, s.hit_after, rec.c_str(),
                    s.us_per_query, s.records, s.bytes);
    }
    std::printf("\nHit@k = target among the k suggestions; Short = Hit@k for 1-2 letter prefixes;\n"
                "Before/After = Hit@k before/after the trend shift; Recovery = queries after the\n"
                "shift until a 500-query window reaches 90%% of the pre-shift Hit@k.\n");
}

}  // namespace ucb
