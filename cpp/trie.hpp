// trie.hpp - the core Trie: insert, search, delete, prefix walk.
// Nodes keep a parent pointer (for borrowing from the parent prefix);
// node ids and word ids are never reused.
#pragma once
#include <memory>
#include <optional>
#include <string>

namespace ucb {

constexpr int ALPHABET = 26;
constexpr std::size_t MAX_WORD_LEN = 64;

enum class Status {
    Ok = 0,
    Invalid = -1,
    NoMem = -2,
    Duplicate = -3,
    NotFound = -4,
    NotCandidate = -5,
    NotDisplayed = -6
};

const char *status_message(Status s);

struct Stats {            // decayed counters
    double shown = 0.0;
    double picked = 0.0;
    long last_t = 0;
};

struct TrieNode {
    std::unique_ptr<TrieNode> child[ALPHABET];
    TrieNode *parent = nullptr;     // used for borrowing
    unsigned node_id = 0;           // never reused
    int n_children = 0;
    bool is_word = false;
    unsigned word_id = 0;           // valid when is_word; never reused
    std::string word;
    Stats global;                   // word stats over all prefixes
    Stats exposure;                 // N(p) for this prefix context
};

// Lowercase a-z only (A-Z folded), 1..MAX_WORD_LEN characters.
std::optional<std::string> normalize_word(const std::string &in);

class Trie {
public:
    Trie();
    ~Trie();
    Trie(const Trie &) = delete;
    Trie &operator=(const Trie &) = delete;

    Status insert(const std::string &w, TrieNode **out = nullptr);   // O(L)
    TrieNode *find_node(const std::string &prefix) const;            // O(L)
    bool contains(const std::string &w) const;
    Status remove(const std::string &w, unsigned *deleted_word_id = nullptr);  // O(L)

    TrieNode *root() const { return root_.get(); }
    std::size_t n_words() const { return n_words_; }
    std::size_t n_nodes() const { return n_nodes_; }

private:
    std::unique_ptr<TrieNode> new_node(TrieNode *parent);
    static void release(std::unique_ptr<TrieNode> &n);

    std::unique_ptr<TrieNode> root_;
    unsigned next_node_id_ = 0;
    unsigned next_word_id_ = 0;
    std::size_t n_words_ = 0;
    std::size_t n_nodes_ = 0;
};

}  // namespace ucb
