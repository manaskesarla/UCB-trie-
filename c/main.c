/*
 * main.c - menu-driven UCB-Trie autocomplete.
 * Usage: ./ucb_trie [dictionary.txt]
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ucb_trie.h"

#define LINE 256

/* Read one line (trimmed). Returns 0 on end of input. */
static int read_line(const char *prompt, char *buf, size_t n)
{
    if (prompt) { printf("%s", prompt); fflush(stdout); }
    if (!fgets(buf, (int)n, stdin)) return 0;
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] != '\n' && !feof(stdin)) {   /* over-long line: discard rest */
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) {}
    }
    char *s = buf;
    while (*s && isspace((unsigned char)*s)) s++;
    memmove(buf, s, strlen(s) + 1);
    len = strlen(buf);
    while (len > 0 && isspace((unsigned char)buf[len - 1])) buf[--len] = '\0';
    return 1;
}

static int read_int(const char *prompt, int *out)
{
    char buf[LINE], *end;
    if (!read_line(prompt, buf, sizeof buf) || !buf[0]) return 0;
    long v = strtol(buf, &end, 10);
    if (*end) return 0;
    *out = (int)v;
    return 1;
}

static int read_double(const char *prompt, double *out)
{
    char buf[LINE], *end;
    if (!read_line(prompt, buf, sizeof buf) || !buf[0]) return 0;
    double v = strtod(buf, &end);
    if (*end) return 0;
    *out = v;
    return 1;
}

static void load_dictionary(UCBTrie *u, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { printf("Cannot open '%s'.\n", path); return; }
    char line[LINE];
    int added = 0, dup = 0, bad = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!line[0]) continue;
        int rc = ucb_insert(u, line);
        if (rc == UCB_OK) added++;
        else if (rc == UCB_ERR_DUPLICATE) dup++;
        else if (rc == UCB_ERR_NOMEM) { printf("Out of memory while loading.\n"); break; }
        else bad++;
    }
    fclose(f);
    printf("Loaded '%s': %d added, %d duplicates, %d invalid lines. Dictionary size: %zu\n",
           path, added, dup, bad, u->trie.n_words);
}

static void print_menu(void)
{
    printf("\n=========== UCB-Trie Autocomplete ===========\n");
    printf(" 1. Insert word                 5. Show statistics for a prefix\n");
    printf(" 2. Delete word                 6. Load dictionary from file\n");
    printf(" 3. Search word                 7. Run simulation (UCB-Trie vs popularity)\n");
    printf(" 4. Type a prefix -> get k suggestions -> click one / type a word / skip\n");
    printf(" 8. Settings (k, c, alpha, depth, half-life, r0, seed)   0. Exit\n");
    printf("=============================================\n");
}

static void do_suggest(UCBTrie *u)
{
    char prefix[LINE], ans[LINE], word[MAX_WORD_LEN + 1];
    if (!read_line("Prefix: ", prefix, sizeof prefix)) return;
    if (normalize_word(prefix, word) != UCB_OK) {
        printf("Invalid prefix: use letters a-z, 1-%d characters.\n", MAX_WORD_LEN);
        return;
    }
    strcpy(prefix, word);

    SuggestionList list;
    int rc = ucb_suggest(u, prefix, u->cfg.k, &list);
    if (rc == UCB_ERR_NOT_FOUND || (rc == UCB_OK && list.count == 0)) {
        printf("No suggestions for '%s'.\n", prefix);
    } else if (rc != UCB_OK) {
        printf("Error: %s\n", ucb_strerror(rc));
        return;
    } else {
        printf("Suggestions for '%s' (query #%ld):\n", prefix, u->clock);
        for (int i = 0; i < list.count; i++)
            printf("  %d. %-20s score %.4f\n", i + 1, list.items[i].word->word, list.items[i].score);
    }

    if (!read_line("Pick a number, type the word you wanted, or press Enter to skip: ",
                   ans, sizeof ans) || !ans[0]) {
        printf("No selection recorded.\n");
        ucb_free_suggestions(&list);
        return;
    }

    char *end;
    long num = strtol(ans, &end, 10);
    if (!*end) {
        if (num >= 1 && num <= list.count) {
            const char *w = list.items[num - 1].word->word;
            rc = ucb_record_click(u, prefix, w);
            if (rc == UCB_OK) printf("Click recorded for '%s'.\n", w);
            else printf("Error: %s\n", ucb_strerror(rc));
        } else {
            printf("No suggestion with that number.\n");
        }
        ucb_free_suggestions(&list);
        return;
    }

    if (normalize_word(ans, word) != UCB_OK) {
        printf("Invalid word.\n");
        ucb_free_suggestions(&list);
        return;
    }
    int shown = 0;
    for (int i = 0; i < list.count; i++)
        if (strcmp(list.items[i].word->word, word) == 0) shown = 1;
    ucb_free_suggestions(&list);

    if (strncmp(word, prefix, strlen(prefix)) != 0) {
        printf("'%s' does not start with '%s'; nothing recorded.\n", word, prefix);
        return;
    }
    if (shown) {
        rc = ucb_record_click(u, prefix, word);
        if (rc == UCB_OK) printf("Click recorded for '%s'.\n", word);
        else printf("Error: %s\n", ucb_strerror(rc));
        return;
    }
    if (!ucb_contains(u, word)) {
        rc = ucb_insert(u, word);
        if (rc != UCB_OK) { printf("Error: %s\n", ucb_strerror(rc)); return; }
        printf("New word '%s' added to the dictionary.\n", word);
    }
    rc = ucb_record_typed(u, prefix, word);
    if (rc == UCB_OK) printf("Typed completion recorded for '%s' (shown +1, picked +1).\n", word);
    else printf("Error: %s\n", ucb_strerror(rc));
}

static void show_word_stats(UCBTrie *u, TrieNode *p, TrieNode *n, int *printed, int *total)
{
    if (!n) return;
    if (n->is_word) {
        (*total)++;
        if (*printed < 40) {
            ScoreBreakdown b;
            ucb_score(u, p, n, &b);
            printf("  %-16s %8.3f %8.3f %8.4f %8.4f %8.4f %8.4f\n",
                   n->word, b.shown, b.picked, b.prior, b.rate, b.bonus, b.score);
            (*printed)++;
        }
    }
    for (int c = 0; c < ALPHABET; c++) show_word_stats(u, p, n->child[c], printed, total);
}

static void do_stats(UCBTrie *u)
{
    char prefix[LINE];
    if (!read_line("Prefix: ", prefix, sizeof prefix)) return;
    TrieNode *p = trie_find_node(&u->trie, prefix);
    if (!p) { printf("No words start with '%s' (or the prefix is invalid).\n", prefix); return; }
    ucb_decay(&p->exposure, u->clock, u->gamma);
    printf("Prefix '%s'  node id %u  N(p) = %.3f  clock = %ld\n",
           prefix, p->node_id, p->exposure.shown, u->clock);
    if (u->cfg.policy == POLICY_POPULARITY)
        printf("(popularity policy: score = global pick count)\n");
    printf("  %-16s %8s %8s %8s %8s %8s %8s\n", "word", "shown", "picked", "prior", "rate", "bonus", "score");
    int printed = 0, total = 0;
    show_word_stats(u, p, p, &printed, &total);
    if (total > printed) printf("  ... and %d more words\n", total - printed);
    printf("Totals: %ld queries, %ld clicks, %ld typed, %zu stats records.\n",
           u->n_queries, u->n_clicks, u->n_typed, u->table.count);
}

static void do_settings(UCBTrie *u)
{
    for (;;) {
        UCBConfig c = u->cfg;
        printf("\n--- Settings ---\n");
        printf(" 1. k (suggestions)            = %d\n", c.k);
        printf(" 2. c (exploration)            = %.3f\n", c.c);
        printf(" 3. alpha (prior strength)     = %.3f\n", c.alpha);
        printf(" 4. depth (parent prefixes)    = %d   (-1 = no borrowing)\n", c.depth);
        printf(" 5. half-life (queries)        = %.1f (0 = no decay)\n", c.half_life);
        printf(" 6. r0 (default rate)          = %.3f\n", c.r0);
        printf(" 7. seed                       = %u\n", (unsigned)c.seed);
        printf(" 8. policy                     = %s\n", c.policy == POLICY_UCB ? "UCB" : "popularity");
        printf(" 0. Back\n");
        int ch;
        if (!read_int("Choice: ", &ch) || ch == 0) return;
        int iv; double dv;
        switch (ch) {
        case 1: if (read_int("k (1-50): ", &iv) && iv >= 1 && iv <= 50) c.k = iv; else printf("Rejected.\n"); break;
        case 2: if (read_double("c (>= 0): ", &dv) && dv >= 0) c.c = dv; else printf("Rejected.\n"); break;
        case 3: if (read_double("alpha (> 0): ", &dv) && dv > 0) c.alpha = dv; else printf("Rejected.\n"); break;
        case 4: if (read_int("depth (-1..10): ", &iv) && iv >= -1 && iv <= 10) c.depth = iv; else printf("Rejected.\n"); break;
        case 5: if (read_double("half-life (>= 0): ", &dv) && dv >= 0) c.half_life = dv; else printf("Rejected.\n"); break;
        case 6: if (read_double("r0 (0..1): ", &dv) && dv >= 0 && dv <= 1) c.r0 = dv; else printf("Rejected.\n"); break;
        case 7: if (read_int("seed (>= 0): ", &iv) && iv >= 0) c.seed = (uint32_t)iv; else printf("Rejected.\n"); break;
        case 8: c.policy = c.policy == POLICY_UCB ? POLICY_POPULARITY : POLICY_UCB; break;
        default: printf("Unknown option.\n");
        }
        ucb_set_config(u, &c);
    }
}

static void do_simulation(UCBTrie *u)
{
    int n = 20000, drift;
    int v;
    if (read_int("Number of queries [20000]: ", &v)) {
        if (v < 100 || v > 5000000) { printf("Use 100 to 5000000 queries.\n"); return; }
        n = v;
    }
    drift = n / 2;
    if (read_int("Trend shift at query [half]: ", &v)) {
        if (v < 0 || v > n) { printf("Shift must be between 0 and %d.\n", n); return; }
        drift = v;
    }
    SimResult r[4];
    if (run_simulation(&u->cfg, n, drift, r) != UCB_OK) { printf("Simulation failed.\n"); return; }
    print_simulation(&u->cfg, n, drift, r);
}

int main(int argc, char **argv)
{
    UCBConfig cfg;
    UCBTrie u;
    ucb_default_config(&cfg);
    if (ucb_create(&u, &cfg) != UCB_OK) { fprintf(stderr, "Out of memory.\n"); return 1; }
    if (argc > 1) load_dictionary(&u, argv[1]);

    char buf[LINE], word[MAX_WORD_LEN + 1];
    for (;;) {
        print_menu();
        int choice;
        if (!read_line("Choice: ", buf, sizeof buf)) break;
        char *end;
        choice = (int)strtol(buf, &end, 10);
        if (!buf[0] || *end) { printf("Please enter a number from the menu.\n"); continue; }
        if (choice == 0) break;

        int rc;
        switch (choice) {
        case 1:
            if (!read_line("Word to insert: ", buf, sizeof buf)) goto done;
            rc = ucb_insert(&u, buf);
            if (rc == UCB_OK) printf("Inserted '%s'.\n", buf);
            else if (rc == UCB_ERR_DUPLICATE) printf("'%s' is already present.\n", buf);
            else printf("Error: %s\n", ucb_strerror(rc));
            break;
        case 2:
            if (!read_line("Word to delete: ", buf, sizeof buf)) goto done;
            rc = ucb_delete(&u, buf);
            if (rc == UCB_OK) printf("Deleted '%s' and its statistics.\n", buf);
            else if (rc == UCB_ERR_NOT_FOUND) printf("'%s' not found.\n", buf);
            else printf("Error: %s\n", ucb_strerror(rc));
            break;
        case 3:
            if (!read_line("Word to search: ", buf, sizeof buf)) goto done;
            if (normalize_word(buf, word) != UCB_OK) printf("Invalid word.\n");
            else printf("'%s' %s.\n", word, ucb_contains(&u, word) ? "found" : "not found");
            break;
        case 4: do_suggest(&u); break;
        case 5: do_stats(&u); break;
        case 6:
            if (!read_line("Dictionary file [../data/dictionary.txt]: ", buf, sizeof buf)) goto done;
            load_dictionary(&u, buf[0] ? buf : "../data/dictionary.txt");
            break;
        case 7: do_simulation(&u); break;
        case 8: do_settings(&u); break;
        default: printf("Unknown option.\n");
        }
    }
done:
    ucb_destroy(&u);
    printf("Goodbye.\n");
    return 0;
}
