"""Menu-driven UCB-Trie autocomplete.

Usage: python3 main.py [dictionary.txt]
"""
import sys

from simulator import print_simulation, run_simulation
from trie import MAX_WORD_LEN, Status, normalize_word
from ucb_trie import POLICY_POPULARITY, POLICY_UCB, UCBTrie, decay

DEFAULT_DICT = "../data/dictionary.txt"


class EndOfInput(Exception):
    pass


def read_line(prompt: str) -> str:
    try:
        return input(prompt).strip()
    except EOFError:
        raise EndOfInput


def read_int(prompt: str):
    try:
        return int(read_line(prompt))
    except ValueError:
        return None


def read_float(prompt: str):
    try:
        return float(read_line(prompt))
    except ValueError:
        return None


def load_dictionary(u: UCBTrie, path: str) -> None:
    try:
        with open(path, encoding="utf-8") as f:
            lines = f.read().splitlines()
    except OSError:
        print(f"Cannot open '{path}'.")
        return
    added = dup = bad = 0
    for line in lines:
        line = line.strip()
        if not line:
            continue
        rc = u.insert(line)
        if rc == Status.OK:
            added += 1
        elif rc == Status.DUPLICATE:
            dup += 1
        else:
            bad += 1
    print(f"Loaded '{path}': {added} added, {dup} duplicates, {bad} invalid lines. "
          f"Dictionary size: {u.trie.n_words}")


def print_menu() -> None:
    print("\n=========== UCB-Trie Autocomplete ===========")
    print(" 1. Insert word                 5. Show statistics for a prefix")
    print(" 2. Delete word                 6. Load dictionary from file")
    print(" 3. Search word                 7. Run simulation (UCB-Trie vs popularity)")
    print(" 4. Type a prefix -> get k suggestions -> click one / type a word / skip")
    print(" 8. Settings (k, c, alpha, depth, half-life, r0, seed)   0. Exit")
    print("=============================================")


def do_suggest(u: UCBTrie) -> None:
    prefix = normalize_word(read_line("Prefix: "))
    if prefix is None:
        print(f"Invalid prefix: use letters a-z, 1-{MAX_WORD_LEN} characters.")
        return
    rc, slate = u.suggest(prefix, u.cfg.k)
    if rc == Status.NOT_FOUND or (rc == Status.OK and not slate):
        print(f"No suggestions for '{prefix}'.")
    elif rc != Status.OK:
        print("Error:", Status.message(rc))
        return
    else:
        print(f"Suggestions for '{prefix}' (query #{u.clock}):")
        for i, s in enumerate(slate, 1):
            print(f"  {i}. {s.word.word:<20} score {s.score:.4f}")

    ans = read_line("Pick a number, type the word you wanted, or press Enter to skip: ")
    if not ans:
        print("No selection recorded.")
        return
    if ans.lstrip("+-").isdigit():
        num = int(ans)
        if 1 <= num <= len(slate):
            w = slate[num - 1].word.word
            rc = u.record_click(prefix, w)
            print(f"Click recorded for '{w}'." if rc == Status.OK else "Error: " + Status.message(rc))
        else:
            print("No suggestion with that number.")
        return

    word = normalize_word(ans)
    if word is None:
        print("Invalid word.")
        return
    if not word.startswith(prefix):
        print(f"'{word}' does not start with '{prefix}'; nothing recorded.")
        return
    if any(s.word.word == word for s in slate):
        rc = u.record_click(prefix, word)
        print(f"Click recorded for '{word}'." if rc == Status.OK else "Error: " + Status.message(rc))
        return
    if not u.contains(word):
        rc = u.insert(word)
        if rc != Status.OK:
            print("Error:", Status.message(rc))
            return
        print(f"New word '{word}' added to the dictionary.")
    rc = u.record_typed(prefix, word)
    if rc == Status.OK:
        print(f"Typed completion recorded for '{word}' (shown +1, picked +1).")
    else:
        print("Error:", Status.message(rc))


def do_stats(u: UCBTrie) -> None:
    prefix = read_line("Prefix: ")
    p = u.trie.find_node(prefix)
    if p is None:
        print(f"No words start with '{prefix}' (or the prefix is invalid).")
        return
    decay(p.exposure, u.clock, u.gamma)
    print(f"Prefix '{prefix}'  node id {p.node_id}  N(p) = {p.exposure.shown:.3f}  clock = {u.clock}")
    if u.cfg.policy == POLICY_POPULARITY:
        print("(popularity policy: score = global pick count)")
    print(f"  {'word':<16} {'shown':>8} {'picked':>8} {'prior':>8} {'rate':>8} {'bonus':>8} {'score':>8}")
    counts = {"printed": 0, "total": 0}

    def walk(n):
        if n is None:
            return
        if n.is_word:
            counts["total"] += 1
            if counts["printed"] < 40:
                b = u.score(p, n, breakdown=True)
                print(f"  {n.word:<16} {b.shown:8.3f} {b.picked:8.3f} {b.prior:8.4f} "
                      f"{b.rate:8.4f} {b.bonus:8.4f} {b.score:8.4f}")
                counts["printed"] += 1
        for child in n.child:
            walk(child)

    walk(p)
    if counts["total"] > counts["printed"]:
        print(f"  ... and {counts['total'] - counts['printed']} more words")
    print(f"Totals: {u.n_queries} queries, {u.n_clicks} clicks, {u.n_typed} typed, "
          f"{u.table.count} stats records.")


def do_settings(u: UCBTrie) -> None:
    while True:
        c = u.cfg
        print("\n--- Settings ---")
        print(f" 1. k (suggestions)            = {c.k}")
        print(f" 2. c (exploration)            = {c.c:.3f}")
        print(f" 3. alpha (prior strength)     = {c.alpha:.3f}")
        print(f" 4. depth (parent prefixes)    = {c.depth}   (-1 = no borrowing)")
        print(f" 5. half-life (queries)        = {c.half_life:.1f} (0 = no decay)")
        print(f" 6. r0 (default rate)          = {c.r0:.3f}")
        print(f" 7. seed                       = {c.seed}")
        print(f" 8. policy                     = {'UCB' if c.policy == POLICY_UCB else 'popularity'}")
        print(" 0. Back")
        ch = read_int("Choice: ")
        if ch is None or ch == 0:
            return
        new = c
        if ch == 1:
            v = read_int("k (1-50): ")
            if v is not None and 1 <= v <= 50: new = c.copy(k=v)
            else: print("Rejected.")
        elif ch == 2:
            v = read_float("c (>= 0): ")
            if v is not None and v >= 0: new = c.copy(c=v)
            else: print("Rejected.")
        elif ch == 3:
            v = read_float("alpha (> 0): ")
            if v is not None and v > 0: new = c.copy(alpha=v)
            else: print("Rejected.")
        elif ch == 4:
            v = read_int("depth (-1..10): ")
            if v is not None and -1 <= v <= 10: new = c.copy(depth=v)
            else: print("Rejected.")
        elif ch == 5:
            v = read_float("half-life (>= 0): ")
            if v is not None and v >= 0: new = c.copy(half_life=v)
            else: print("Rejected.")
        elif ch == 6:
            v = read_float("r0 (0..1): ")
            if v is not None and 0 <= v <= 1: new = c.copy(r0=v)
            else: print("Rejected.")
        elif ch == 7:
            v = read_int("seed (>= 0): ")
            if v is not None and 0 <= v <= 0xFFFFFFFF: new = c.copy(seed=v)
            else: print("Rejected.")
        elif ch == 8:
            new = c.copy(policy=POLICY_POPULARITY if c.policy == POLICY_UCB else POLICY_UCB)
        else:
            print("Unknown option.")
        u.set_config(new)


def do_simulation(u: UCBTrie) -> None:
    n = 20000
    s = read_line("Number of queries [20000]: ")
    if s:
        if not s.isdigit() or not (100 <= int(s) <= 5000000):
            print("Use 100 to 5000000 queries.")
            return
        n = int(s)
    drift = n // 2
    s = read_line("Trend shift at query [half]: ")
    if s:
        if not s.isdigit() or int(s) > n:
            print(f"Shift must be between 0 and {n}.")
            return
        drift = int(s)
    print_simulation(u.cfg, n, drift, run_simulation(u.cfg, n, drift))


def main() -> None:
    u = UCBTrie()
    if len(sys.argv) > 1:
        load_dictionary(u, sys.argv[1])
    try:
        while True:
            print_menu()
            choice = read_line("Choice: ")
            if not choice.isdigit():
                print("Please enter a number from the menu.")
                continue
            choice = int(choice)
            if choice == 0:
                break
            if choice == 1:
                w = read_line("Word to insert: ")
                rc = u.insert(w)
                if rc == Status.OK: print(f"Inserted '{w}'.")
                elif rc == Status.DUPLICATE: print(f"'{w}' is already present.")
                else: print("Error:", Status.message(rc))
            elif choice == 2:
                w = read_line("Word to delete: ")
                rc = u.delete(w)
                if rc == Status.OK: print(f"Deleted '{w}' and its statistics.")
                elif rc == Status.NOT_FOUND: print(f"'{w}' not found.")
                else: print("Error:", Status.message(rc))
            elif choice == 3:
                w = normalize_word(read_line("Word to search: "))
                if w is None: print("Invalid word.")
                else: print(f"'{w}' {'found' if u.contains(w) else 'not found'}.")
            elif choice == 4:
                do_suggest(u)
            elif choice == 5:
                do_stats(u)
            elif choice == 6:
                path = read_line(f"Dictionary file [{DEFAULT_DICT}]: ")
                load_dictionary(u, path or DEFAULT_DICT)
            elif choice == 7:
                do_simulation(u)
            elif choice == 8:
                do_settings(u)
            else:
                print("Unknown option.")
    except (EndOfInput, KeyboardInterrupt):
        pass
    print("Goodbye.")


if __name__ == "__main__":
    main()
