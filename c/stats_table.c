/*
 * stats_table.c - hash table with separate chaining.
 * Key = (prefix node id, word id); value = Stats (shown, picked, last_t).
 * Lookups never allocate; records are created only for words that are
 * actually displayed or typed. The table doubles at load factor 0.75.
 */
#include <stdlib.h>
#include <string.h>
#include "ucb_trie.h"

static size_t hash_key(unsigned pid, unsigned wid, size_t n)
{
    uint64_t h = (uint64_t)pid * 2654435761u;
    h ^= (uint64_t)wid + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return (size_t)(h % n);
}

int table_init(StatsTable *t, size_t nbuckets)
{
    if (nbuckets < 8) nbuckets = 8;
    t->bucket = (Entry **)calloc(nbuckets, sizeof(Entry *));
    if (!t->bucket) return UCB_ERR_NOMEM;
    t->nbuckets = nbuckets;
    t->count = 0;
    return UCB_OK;
}

void table_free(StatsTable *t)
{
    for (size_t i = 0; i < t->nbuckets; i++) {
        Entry *e = t->bucket[i];
        while (e) { Entry *nx = e->next; free(e); e = nx; }
    }
    free(t->bucket);
    memset(t, 0, sizeof(*t));
}

/* O(1) expected. Returns NULL when absent. */
Entry *table_find(const StatsTable *t, unsigned pid, unsigned wid)
{
    size_t h = hash_key(pid, wid, t->nbuckets);
    for (Entry *e = t->bucket[h]; e; e = e->next)
        if (e->prefix_id == pid && e->word_id == wid) return e;
    return NULL;
}

static int table_resize(StatsTable *t, size_t new_n)
{
    Entry **nb = (Entry **)calloc(new_n, sizeof(Entry *));
    if (!nb) return UCB_ERR_NOMEM;
    for (size_t i = 0; i < t->nbuckets; i++) {
        Entry *e = t->bucket[i];
        while (e) {
            Entry *nx = e->next;
            size_t h = hash_key(e->prefix_id, e->word_id, new_n);
            e->next = nb[h];
            nb[h] = e;
            e = nx;
        }
    }
    free(t->bucket);
    t->bucket = nb;
    t->nbuckets = new_n;
    return UCB_OK;
}

Entry *table_get_or_create(StatsTable *t, unsigned pid, unsigned wid, long now)
{
    Entry *e = table_find(t, pid, wid);
    if (e) return e;

    if ((double)(t->count + 1) > 0.75 * (double)t->nbuckets)
        table_resize(t, t->nbuckets * 2);   /* on failure keep the old table */

    e = (Entry *)calloc(1, sizeof(Entry));
    if (!e) return NULL;
    e->prefix_id = pid;
    e->word_id   = wid;
    e->s.last_t  = now;
    size_t h = hash_key(pid, wid, t->nbuckets);
    e->next = t->bucket[h];
    t->bucket[h] = e;
    t->count++;
    return e;
}

/* Remove every record of a word (used by delete). O(buckets + records). */
size_t table_remove_word(StatsTable *t, unsigned wid)
{
    size_t removed = 0;
    for (size_t i = 0; i < t->nbuckets; i++) {
        Entry **pp = &t->bucket[i];
        while (*pp) {
            if ((*pp)->word_id == wid) {
                Entry *dead = *pp;
                *pp = dead->next;
                free(dead);
                removed++;
            } else {
                pp = &(*pp)->next;
            }
        }
    }
    t->count -= removed;
    return removed;
}
