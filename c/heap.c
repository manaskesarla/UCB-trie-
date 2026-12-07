/*
 * heap.c - array-based min-heap holding at most k items.
 * The root is the weakest of the current best k, so a new candidate only
 * has to beat the root: O(M log k) for M candidates.
 * Items are ordered by (score, tie) where tie is a seeded random key.
 */
#include <stdlib.h>
#include "ucb_trie.h"

int heap_init(Heap *h, int k)
{
    h->size = 0;
    h->k = k;
    h->a = (HeapItem *)malloc(sizeof(HeapItem) * (size_t)(k > 0 ? k : 1));
    return h->a ? UCB_OK : UCB_ERR_NOMEM;
}

void heap_free(Heap *h)
{
    free(h->a);
    h->a = NULL;
    h->size = h->k = 0;
}

int heap_item_less(const HeapItem *x, const HeapItem *y)
{
    if (x->score != y->score) return x->score < y->score;
    return x->tie < y->tie;
}

static void swap_items(HeapItem *x, HeapItem *y)
{
    HeapItem t = *x; *x = *y; *y = t;
}

static void sift_up(Heap *h, int i)
{
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!heap_item_less(&h->a[i], &h->a[p])) break;
        swap_items(&h->a[i], &h->a[p]);
        i = p;
    }
}

static void sift_down(Heap *h, int i)
{
    for (;;) {
        int l = 2 * i + 1, r = l + 1, s = i;
        if (l < h->size && heap_item_less(&h->a[l], &h->a[s])) s = l;
        if (r < h->size && heap_item_less(&h->a[r], &h->a[s])) s = r;
        if (s == i) break;
        swap_items(&h->a[i], &h->a[s]);
        i = s;
    }
}

void heap_push(Heap *h, HeapItem it)
{
    if (h->size >= h->k) return;
    h->a[h->size] = it;
    sift_up(h, h->size++);
}

void heap_replace_min(Heap *h, HeapItem it)
{
    h->a[0] = it;
    sift_down(h, 0);
}

HeapItem heap_pop_min(Heap *h)
{
    HeapItem top = h->a[0];
    h->a[0] = h->a[--h->size];
    sift_down(h, 0);
    return top;
}

void heap_offer(Heap *h, HeapItem it)
{
    if (h->k <= 0) return;
    if (h->size < h->k) heap_push(h, it);
    else if (heap_item_less(&h->a[0], &it)) heap_replace_min(h, it);
}

/* Pop everything; out[0] is the best item. Returns the number of items. */
int heap_sort_desc(Heap *h, HeapItem *out)
{
    int n = h->size;
    for (int i = n - 1; i >= 0; i--) out[i] = heap_pop_min(h);
    return n;
}
