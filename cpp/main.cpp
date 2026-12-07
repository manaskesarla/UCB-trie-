// main.cpp - menu-driven UCB-Trie autocomplete.
// Usage: ./ucb_trie [dictionary.txt]
#include <cstdio>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include "simulator.hpp"
#include "ucb_trie.hpp"

using namespace ucb;

namespace {

const char *DEFAULT_DICT = "../data/dictionary.txt";

struct EndOfInput {};

std::string trim(const std::string &s) {
    std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    std::size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string read_line(const std::string &prompt) {
    std::cout << prompt << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) throw EndOfInput{};
    return trim(line);
}

std::optional<long> parse_int(const std::string &s) {
    if (s.empty()) return std::nullopt;
    try {
        std::size_t used = 0;
        long v = std::stol(s, &used);
        if (used != s.size()) return std::nullopt;
        return v;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<double> parse_double(const std::string &s) {
    if (s.empty()) return std::nullopt;
    try {
        std::size_t used = 0;
        double v = std::stod(s, &used);
        if (used != s.size()) return std::nullopt;
        return v;
    } catch (...) {
        return std::nullopt;
    }
}

void load_dictionary(UCBTrie &u, const std::string &path) {
    std::ifstream f(path);
    if (!f) { std::printf("Cannot open '%s'.\n", path.c_str()); return; }
    int added = 0, dup = 0, bad = 0;
    std::string line;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty()) continue;
        Status rc = u.insert(line);
        if (rc == Status::Ok) ++added;
        else if (rc == Status::Duplicate) ++dup;
        else ++bad;
    }
    std::printf("Loaded '%s': %d added, %d duplicates, %d invalid lines. Dictionary size: %zu\n",
                path.c_str(), added, dup, bad, u.trie().n_words());
}

void print_menu() {
    std::printf("\n=========== UCB-Trie Autocomplete ===========\n");
    std::printf(" 1. Insert word                 5. Show statistics for a prefix\n");
    std::printf(" 2. Delete word                 6. Load dictionary from file\n");
    std::printf(" 3. Search word                 7. Run simulation (UCB-Trie vs popularity)\n");
    std::printf(" 4. Type a prefix -> get k suggestions -> click one / type a word / skip\n");
    std::printf(" 8. Settings (k, c, alpha, depth, half-life, r0, seed)   0. Exit\n");
    std::printf("=============================================\n");
}

void report(Status rc, const std::string &ok_msg) {
    if (rc == Status::Ok) std::printf("%s\n", ok_msg.c_str());
    else std::printf("Error: %s\n", status_message(rc));
}

void do_suggest(UCBTrie &u) {
    auto prefix_opt = normalize_word(read_line("Prefix: "));
    if (!prefix_opt) {
        std::printf("Invalid prefix: use letters a-z, 1-%zu characters.\n", MAX_WORD_LEN);
        return;
    }
    const std::string prefix = *prefix_opt;
    std::vector<Suggestion> slate;
    Status rc = u.suggest(prefix, u.config().k, slate);
    if (rc == Status::NotFound || (rc == Status::Ok && slate.empty())) {
        std::printf("No suggestions for '%s'.\n", prefix.c_str());
    } else if (rc != Status::Ok) {
        std::printf("Error: %s\n", status_message(rc));
        return;
    } else {
        std::printf("Suggestions for '%s' (query #%ld):\n", prefix.c_str(), u.clock());
        for (std::size_t i = 0; i < slate.size(); i++)
            std::printf("  %zu. %-20s score %.4f\n", i + 1, slate[i].word->word.c_str(), slate[i].score);
    }

    std::string ans = read_line("Pick a number, type the word you wanted, or press Enter to skip: ");
    if (ans.empty()) { std::printf("No selection recorded.\n"); return; }

    if (auto num = parse_int(ans)) {
        if (*num >= 1 && *num <= static_cast<long>(slate.size())) {
            std::string w = slate[static_cast<std::size_t>(*num - 1)].word->word;
            report(u.record_click(prefix, w), "Click recorded for '" + w + "'.");
        } else {
            std::printf("No suggestion with that number.\n");
        }
        return;
    }

    auto word_opt = normalize_word(ans);
    if (!word_opt) { std::printf("Invalid word.\n"); return; }
    const std::string word = *word_opt;
    if (word.compare(0, prefix.size(), prefix) != 0) {
        std::printf("'%s' does not start with '%s'; nothing recorded.\n", word.c_str(), prefix.c_str());
        return;
    }
    for (const Suggestion &s : slate) {
        if (s.word->word == word) {
            report(u.record_click(prefix, word), "Click recorded for '" + word + "'.");
            return;
        }
    }
    if (!u.contains(word)) {
        Status ins = u.insert(word);
        if (ins != Status::Ok) { std::printf("Error: %s\n", status_message(ins)); return; }
        std::printf("New word '%s' added to the dictionary.\n", word.c_str());
    }
    report(u.record_typed(prefix, word),
           "Typed completion recorded for '" + word + "' (shown +1, picked +1).");
}

void show_word_stats(UCBTrie &u, TrieNode *p, TrieNode *n, int &printed, int &total) {
    if (!n) return;
    if (n->is_word) {
        ++total;
        if (printed < 40) {
            ScoreBreakdown b;
            u.score(p, n, &b);
            std::printf("  %-16s %8.3f %8.3f %8.4f %8.4f %8.4f %8.4f\n", n->word.c_str(), b.shown,
                        b.picked, b.prior, b.rate, b.bonus, b.score);
            ++printed;
        }
    }
    for (auto &c : n->child) show_word_stats(u, p, c.get(), printed, total);
}

void do_stats(UCBTrie &u) {
    std::string prefix = read_line("Prefix: ");
    TrieNode *p = u.trie().find_node(prefix);
    if (!p) {
        std::printf("No words start with '%s' (or the prefix is invalid).\n", prefix.c_str());
        return;
    }
    decay(p->exposure, u.clock(), u.gamma());
    std::printf("Prefix '%s'  node id %u  N(p) = %.3f  clock = %ld\n", prefix.c_str(), p->node_id,
                p->exposure.shown, u.clock());
    if (u.config().policy == Policy::Popularity)
        std::printf("(popularity policy: score = global pick count)\n");
    std::printf("  %-16s %8s %8s %8s %8s %8s %8s\n", "word", "shown", "picked", "prior", "rate",
                "bonus", "score");
    int printed = 0, total = 0;
    show_word_stats(u, p, p, printed, total);
    if (total > printed) std::printf("  ... and %d more words\n", total - printed);
    std::printf("Totals: %ld queries, %ld clicks, %ld typed, %zu stats records.\n", u.n_queries(),
                u.n_clicks(), u.n_typed(), u.table().count());
}

void do_settings(UCBTrie &u) {
    for (;;) {
        Config c = u.config();
        std::printf("\n--- Settings ---\n");
        std::printf(" 1. k (suggestions)            = %d\n", c.k);
        std::printf(" 2. c (exploration)            = %.3f\n", c.c);
        std::printf(" 3. alpha (prior strength)     = %.3f\n", c.alpha);
        std::printf(" 4. depth (parent prefixes)    = %d   (-1 = no borrowing)\n", c.depth);
        std::printf(" 5. half-life (queries)        = %.1f (0 = no decay)\n", c.half_life);
        std::printf(" 6. r0 (default rate)          = %.3f\n", c.r0);
        std::printf(" 7. seed                       = %u\n", static_cast<unsigned>(c.seed));
        std::printf(" 8. policy                     = %s\n", c.policy == Policy::UCB ? "UCB" : "popularity");
        std::printf(" 0. Back\n");
        auto ch = parse_int(read_line("Choice: "));
        if (!ch || *ch == 0) return;
        switch (*ch) {
        case 1: { auto v = parse_int(read_line("k (1-50): "));
                  if (v && *v >= 1 && *v <= 50) c.k = static_cast<int>(*v); else std::printf("Rejected.\n"); break; }
        case 2: { auto v = parse_double(read_line("c (>= 0): "));
                  if (v && *v >= 0) c.c = *v; else std::printf("Rejected.\n"); break; }
        case 3: { auto v = parse_double(read_line("alpha (> 0): "));
                  if (v && *v > 0) c.alpha = *v; else std::printf("Rejected.\n"); break; }
        case 4: { auto v = parse_int(read_line("depth (-1..10): "));
                  if (v && *v >= -1 && *v <= 10) c.depth = static_cast<int>(*v); else std::printf("Rejected.\n"); break; }
        case 5: { auto v = parse_double(read_line("half-life (>= 0): "));
                  if (v && *v >= 0) c.half_life = *v; else std::printf("Rejected.\n"); break; }
        case 6: { auto v = parse_double(read_line("r0 (0..1): "));
                  if (v && *v >= 0 && *v <= 1) c.r0 = *v; else std::printf("Rejected.\n"); break; }
        case 7: { auto v = parse_int(read_line("seed (>= 0): "));
                  if (v && *v >= 0 && *v <= 0xFFFFFFFFL) c.seed = static_cast<uint32_t>(*v); else std::printf("Rejected.\n"); break; }
        case 8: c.policy = c.policy == Policy::UCB ? Policy::Popularity : Policy::UCB; break;
        default: std::printf("Unknown option.\n");
        }
        u.set_config(c);
    }
}

void do_simulation(UCBTrie &u) {
    int n = 20000;
    std::string s = read_line("Number of queries [20000]: ");
    if (!s.empty()) {
        auto v = parse_int(s);
        if (!v || *v < 100 || *v > 5000000) { std::printf("Use 100 to 5000000 queries.\n"); return; }
        n = static_cast<int>(*v);
    }
    int drift = n / 2;
    s = read_line("Trend shift at query [half]: ");
    if (!s.empty()) {
        auto v = parse_int(s);
        if (!v || *v < 0 || *v > n) { std::printf("Shift must be between 0 and %d.\n", n); return; }
        drift = static_cast<int>(*v);
    }
    print_simulation(u.config(), n, drift, run_simulation(u.config(), n, drift));
}

}  // namespace

int main(int argc, char **argv) {
    UCBTrie u;
    if (argc > 1) load_dictionary(u, argv[1]);
    try {
        for (;;) {
            print_menu();
            auto choice = parse_int(read_line("Choice: "));
            if (!choice) { std::printf("Please enter a number from the menu.\n"); continue; }
            if (*choice == 0) break;
            switch (*choice) {
            case 1: {
                std::string w = read_line("Word to insert: ");
                Status rc = u.insert(w);
                if (rc == Status::Ok) std::printf("Inserted '%s'.\n", w.c_str());
                else if (rc == Status::Duplicate) std::printf("'%s' is already present.\n", w.c_str());
                else std::printf("Error: %s\n", status_message(rc));
                break;
            }
            case 2: {
                std::string w = read_line("Word to delete: ");
                Status rc = u.remove(w);
                if (rc == Status::Ok) std::printf("Deleted '%s' and its statistics.\n", w.c_str());
                else if (rc == Status::NotFound) std::printf("'%s' not found.\n", w.c_str());
                else std::printf("Error: %s\n", status_message(rc));
                break;
            }
            case 3: {
                auto w = normalize_word(read_line("Word to search: "));
                if (!w) std::printf("Invalid word.\n");
                else std::printf("'%s' %s.\n", w->c_str(), u.contains(*w) ? "found" : "not found");
                break;
            }
            case 4: do_suggest(u); break;
            case 5: do_stats(u); break;
            case 6: {
                std::string path = read_line(std::string("Dictionary file [") + DEFAULT_DICT + "]: ");
                load_dictionary(u, path.empty() ? DEFAULT_DICT : path);
                break;
            }
            case 7: do_simulation(u); break;
            case 8: do_settings(u); break;
            default: std::printf("Unknown option.\n");
            }
        }
    } catch (const EndOfInput &) {
    }
    std::printf("Goodbye.\n");
    return 0;
}
