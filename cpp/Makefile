# UCB-Trie (C++) - build with: make      run tests with: make test
CXX      ?= c++
# -ffp-contract=off keeps floating-point results identical to the C and Python versions
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2 -ffp-contract=off

LIB_SRC = trie.cpp stats_table.cpp heap.cpp ucb_trie.cpp simulator.cpp
HDR     = rng.hpp trie.hpp stats_table.hpp heap.hpp ucb_trie.hpp simulator.hpp

all: ucb_trie tests

ucb_trie: main.cpp $(LIB_SRC) $(HDR)
	$(CXX) $(CXXFLAGS) -o $@ main.cpp $(LIB_SRC)

tests: tests.cpp $(LIB_SRC) $(HDR)
	$(CXX) $(CXXFLAGS) -o $@ tests.cpp $(LIB_SRC)

test: tests
	./tests

clean:
	rm -f ucb_trie tests

.PHONY: all test clean
