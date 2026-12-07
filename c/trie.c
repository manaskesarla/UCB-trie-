/*
 * trie.c - the core Trie: insert, search, delete, prefix walk.
 * Every node keeps a parent pointer (for borrowing statistics from the
 * parent prefix) and a node id that is never reused.
 */
#include <stdlib.h>
#include <string.h>
#include "ucb_trie.h"

/* Copy `in` to `out` in lowercase. Only letters a-z (A-Z are folded) are
 * accepted; empty and over-long strings are rejected. `out` must hold
 * MAX_WORD_LEN + 1 bytes. */
int normalize_word(const char *in, char *out)
{
    size_t n = 0;
    if (!in) return UCB_ERR_INVALID;
    for (; in[n]; n++) {
        char ch = in[n];
        if (n >= MAX_WORD_LEN) return UCB_ERR_INVALID;
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if (ch < 'a' || ch > 'z') return UCB_ERR_INVALID;
        out[n] = ch;
    }
    if (n == 0) return UCB_ERR_INVALID;
    out[n] = '\0';
    return UCB_OK;
}

static TrieNode *new_node(Trie *t, TrieNode *parent)
{
    TrieNode *n = (TrieNode *)calloc(1, sizeof(TrieNode));
    if (!n) return NULL;
    n->parent  = parent;
    n->node_id = t->next_node_id++;
    t->n_nodes++;
    return n;
}

int trie_init(Trie *t)
{
    memset(t, 0, sizeof(*t));
    t->root = new_node(t, NULL);
    return t->root ? UCB_OK : UCB_ERR_NOMEM;
}

static void free_subtree(TrieNode *n)
{
    if (!n) return;
    for (int c = 0; c < ALPHABET; c++) free_subtree(n->child[c]);
    free(n->word);
    free(n);
}

void trie_free(Trie *t)
{
    free_subtree(t->root);
    memset(t, 0, sizeof(*t));
}

/* O(L): create missing nodes, mark the word end, assign a fresh word id. */
int trie_insert(Trie *t, const char *w, TrieNode **out)
{
    char buf[MAX_WORD_LEN + 1];
    if (normalize_word(w, buf) != UCB_OK) return UCB_ERR_INVALID;

    TrieNode *cur = t->root;
    for (int i = 0; buf[i]; i++) {
        int c = buf[i] - 'a';
        if (!cur->child[c]) {
            cur->child[c] = new_node(t, cur);
            if (!cur->child[c]) return UCB_ERR_NOMEM;
            cur->n_children++;
        }
        cur = cur->child[c];
    }
    if (out) *out = cur;
    if (cur->is_word) return UCB_ERR_DUPLICATE;

    char *copy = (char *)malloc(strlen(buf) + 1);
    if (!copy) return UCB_ERR_NOMEM;
    strcpy(copy, buf);

    cur->is_word = 1;
    cur->word    = copy;
    cur->word_id = t->next_word_id++;          /* never reused */
    memset(&cur->global, 0, sizeof(Stats));
    t->n_words++;
    return UCB_OK;
}

/* O(L): walk to the node for `prefix` (word or not). NULL if absent. */
TrieNode *trie_find_node(const Trie *t, const char *prefix)
{
    char buf[MAX_WORD_LEN + 1];
    if (!t->root || normalize_word(prefix, buf) != UCB_OK) return NULL;
    TrieNode *cur = t->root;
    for (int i = 0; buf[i] && cur; i++) cur = cur->child[buf[i] - 'a'];
    return cur;
}

int trie_contains(const Trie *t, const char *w)
{
    TrieNode *n = trie_find_node(t, w);
    return n && n->is_word;
}

/* O(L): clear the marker and free nodes back toward the root while they
 * have no children and are not the end of another word. */
int trie_delete(Trie *t, const char *w, unsigned *deleted_word_id)
{
    char buf[MAX_WORD_LEN + 1];
    if (normalize_word(w, buf) != UCB_OK) return UCB_ERR_INVALID;
    TrieNode *cur = trie_find_node(t, buf);
    if (!cur || !cur->is_word) return UCB_ERR_NOT_FOUND;

    if (deleted_word_id) *deleted_word_id = cur->word_id;
    cur->is_word = 0;
    free(cur->word);
    cur->word = NULL;
    t->n_words--;

    while (cur != t->root && !cur->is_word && cur->n_children == 0) {
        TrieNode *parent = cur->parent;
        for (int c = 0; c < ALPHABET; c++) {
            if (parent->child[c] == cur) {
                parent->child[c] = NULL;
                parent->n_children--;
                break;
            }
        }
        free(cur);
        t->n_nodes--;
        cur = parent;
    }
    return UCB_OK;
}
