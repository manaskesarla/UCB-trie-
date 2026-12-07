# UCB-Trie (C) - build with: make      run tests with: make test
CC      ?= cc
# -ffp-contract=off keeps floating-point results identical to the Python and C++ versions
CFLAGS  ?= -std=c99 -Wall -Wextra -O2 -ffp-contract=off
LDLIBS  = -lm

LIB_SRC = trie.c stats_table.c heap.c ucb.c simulator.c
HDR     = ucb_trie.h

all: ucb_trie tests

ucb_trie: main.c $(LIB_SRC) $(HDR)
	$(CC) $(CFLAGS) -o $@ main.c $(LIB_SRC) $(LDLIBS)

tests: tests.c $(LIB_SRC) $(HDR)
	$(CC) $(CFLAGS) -o $@ tests.c $(LIB_SRC) $(LDLIBS)

test: tests
	./tests

clean:
	rm -f ucb_trie tests

.PHONY: all test clean
