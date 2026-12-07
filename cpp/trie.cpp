// trie.cpp - Trie implementation.
#include "trie.hpp"

namespace ucb {

const char *status_message(Status s) {
    switch (s) {
    case Status::Ok:           return "ok";
    case Status::Invalid:      return "invalid input (use letters a-z, 1-64 characters)";
    case Status::NoMem:        return "out of memory";
    case Status::Duplicate:    return "already present";
    case Status::NotFound:     return "not found";
    case Status::NotCandidate: return "word does not start with the prefix";
    case Status::NotDisplayed: return "word was not displayed for this prefix";
    }
    return "unknown error";
}

std::optional<std::string> normalize_word(const std::string &in) {
    if (in.empty() || in.size() > MAX_WORD_LEN) return std::nullopt;
    std::string out;
    out.reserve(in.size());
    for (char ch : in) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (ch < 'a' || ch > 'z') return std::nullopt;
        out.push_back(ch);
    }
    return out;
}

Trie::Trie() { root_ = new_node(nullptr); }  // after the id counters are initialised

// Free iteratively-by-recursion child first (depth <= 64), so long chains
// never overflow through nested unique_ptr destructors.
void Trie::release(std::unique_ptr<TrieNode> &n) {
    if (!n) return;
    for (auto &c : n->child) release(c);
    n.reset();
}

Trie::~Trie() { release(root_); }

std::unique_ptr<TrieNode> Trie::new_node(TrieNode *parent) {
    auto n = std::make_unique<TrieNode>();
    n->parent = parent;
    n->node_id = next_node_id_++;
    ++n_nodes_;
    return n;
}

Status Trie::insert(const std::string &word, TrieNode **out) {
    auto w = normalize_word(word);
    if (!w) return Status::Invalid;
    TrieNode *cur = root_.get();
    for (char ch : *w) {
        int c = ch - 'a';
        if (!cur->child[c]) {
            cur->child[c] = new_node(cur);
            ++cur->n_children;
        }
        cur = cur->child[c].get();
    }
    if (out) *out = cur;
    if (cur->is_word) return Status::Duplicate;
    cur->is_word = true;
    cur->word = *w;
    cur->word_id = next_word_id_++;     // never reused
    cur->global = Stats{};
    ++n_words_;
    return Status::Ok;
}

TrieNode *Trie::find_node(const std::string &prefix) const {
    auto p = normalize_word(prefix);
    if (!p) return nullptr;
    TrieNode *cur = root_.get();
    for (char ch : *p) {
        cur = cur->child[ch - 'a'].get();
        if (!cur) return nullptr;
    }
    return cur;
}

bool Trie::contains(const std::string &w) const {
    TrieNode *n = find_node(w);
    return n && n->is_word;
}

Status Trie::remove(const std::string &word, unsigned *deleted_word_id) {
    auto w = normalize_word(word);
    if (!w) return Status::Invalid;
    TrieNode *cur = find_node(*w);
    if (!cur || !cur->is_word) return Status::NotFound;

    if (deleted_word_id) *deleted_word_id = cur->word_id;
    cur->is_word = false;
    cur->word.clear();
    --n_words_;

    // free nodes back toward the root while they are unused
    while (cur != root_.get() && !cur->is_word && cur->n_children == 0) {
        TrieNode *parent = cur->parent;
        for (auto &c : parent->child) {
            if (c.get() == cur) {
                c.reset();
                --parent->n_children;
                break;
            }
        }
        --n_nodes_;
        cur = parent;
    }
    return Status::Ok;
}

}  // namespace ucb
