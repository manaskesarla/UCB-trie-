"""Unit tests for the Python implementation. Run: python3 test_ucb_trie.py"""
import math
import unittest

from heap import HeapItem, MinHeap, item_less
from simulator import run_simulation
from stats_table import StatsTable
from trie import Stats, Status, Trie
from ucb_trie import UCBConfig, UCBTrie, decay


class TestTrie(unittest.TestCase):
    def test_insert_search_delete(self):
        t = Trie()
        self.assertEqual(t.insert("car")[0], Status.OK)
        self.assertEqual(t.insert("cart")[0], Status.OK)
        self.assertEqual(t.insert("cat")[0], Status.OK)
        self.assertEqual(t.insert("car")[0], Status.DUPLICATE)
        self.assertEqual(t.insert("")[0], Status.INVALID)
        self.assertEqual(t.insert("c4r")[0], Status.INVALID)
        self.assertEqual(t.insert("a" * 80)[0], Status.INVALID)
        self.assertEqual(t.insert("CAB")[0], Status.OK)          # folded
        self.assertTrue(t.contains("cab"))
        self.assertEqual(t.n_words, 4)
        self.assertFalse(t.contains("ca"))
        self.assertIsNotNone(t.find_node("ca"))

        old_id = t.find_node("car").word_id
        self.assertEqual(t.delete("car")[0], Status.OK)          # prefix of cart
        self.assertTrue(t.contains("cart") and not t.contains("car"))
        self.assertEqual(t.delete("car")[0], Status.NOT_FOUND)
        self.assertEqual(t.delete("cat")[0], Status.OK)
        self.assertIsNone(t.find_node("cat"))
        t.insert("car")
        self.assertNotEqual(t.find_node("car").word_id, old_id)  # ids never reused

        before = t.n_nodes
        t.insert("dog")
        t.delete("dog")
        self.assertEqual(t.n_nodes, before)


class TestHeap(unittest.TestCase):
    def test_top_k(self):
        h = MinHeap(3)
        for i, s in enumerate([0.5, 2.0, 1.0, 3.0, 0.1, 2.5]):
            h.offer(HeapItem(None, s, i))
        self.assertEqual([it.score for it in h.sort_desc()], [3.0, 2.5, 2.0])
        self.assertEqual(h.size, 0)

    def test_ties_and_k1(self):
        self.assertTrue(item_less(HeapItem(None, 1.0, 5), HeapItem(None, 1.0, 9)))
        h = MinHeap(1)
        h.offer(HeapItem(None, 1.0, 1))
        h.offer(HeapItem(None, 4.0, 1))
        self.assertEqual(h.size, 1)
        self.assertEqual(h.a[0].score, 4.0)
        h0 = MinHeap(0)
        h0.offer(HeapItem(None, 1.0, 1))
        self.assertEqual(h0.size, 0)


class TestTable(unittest.TestCase):
    def test_table(self):
        t = StatsTable(8)
        self.assertIsNone(t.find(1, 2))
        self.assertEqual(t.count, 0)
        for p in range(50):
            for w in range(20):
                t.get_or_create(p, w, 0)
        self.assertEqual(t.count, 1000)
        self.assertGreaterEqual(t.nbuckets, 1000 / 0.75)
        e = t.find(7, 3)
        self.assertTrue(e is not None and e.prefix_id == 7 and e.word_id == 3)
        self.assertIs(t.get_or_create(7, 3, 0), e)
        self.assertEqual(t.remove_word(3), 50)
        self.assertIsNone(t.find(7, 3))
        self.assertEqual(t.count, 950)


class TestDecay(unittest.TestCase):
    def test_decay(self):
        s = Stats(0)
        s.shown, s.picked = 8.0, 4.0
        g = math.pow(0.5, 1.0 / 100.0)
        decay(s, 0, g)
        self.assertEqual(s.shown, 8.0)
        decay(s, 100, g)
        self.assertAlmostEqual(s.shown, 4.0, places=9)
        self.assertAlmostEqual(s.picked, 2.0, places=9)
        decay(s, 50, g)                                          # reversal ignored
        self.assertEqual(s.last_t, 100)
        decay(s, 100100, g)
        self.assertEqual((s.shown, s.picked), (0.0, 0.0))


class TestScoring(unittest.TestCase):
    def test_cold_and_worked_example(self):
        cfg = UCBConfig()
        u = UCBTrie(cfg)
        for w in ("cat", "car", "cab"):
            u.insert(w)
        p = u.trie.find_node("ca")
        b = u.score(p, u.trie.find_node("cab"), breakdown=True)
        self.assertAlmostEqual(b.prior, cfg.r0)
        self.assertAlmostEqual(b.score, cfg.r0)

        u.set_config(cfg.copy(c=math.sqrt(2.0), alpha=1e-9, depth=-1, half_life=0.0))
        data = {"cat": (10, 6, 1.38), "car": (10, 5, 1.28), "cab": (1, 1, 3.47)}
        for w, (m, r, _) in data.items():
            e = u.table.get_or_create(p.node_id, u.trie.find_node(w).word_id, 0)
            e.s.shown, e.s.picked = float(m), float(r)
        p.exposure.shown = 21.0
        for w, (_, _, expect) in data.items():
            self.assertAlmostEqual(u.score(p, u.trie.find_node(w)), expect, delta=0.01)
        rc, slate = u.suggest("ca", 2)
        self.assertEqual([s.word.word for s in slate], ["cab", "cat"])

    def test_borrowing_and_events(self):
        u = UCBTrie(UCBConfig(half_life=0.0))
        for w in ("cat", "car", "cart"):
            u.insert(w)
        self.assertEqual(u.suggest("ca", 0)[0], Status.INVALID)
        self.assertEqual(u.suggest("zz", 3)[0], Status.NOT_FOUND)
        rc, slate = u.suggest("ca", 10)
        self.assertEqual(len(slate), 3)
        self.assertEqual(u.record_click("ca", "cat"), Status.OK)
        self.assertEqual(u.record_click("car", "cart"), Status.NOT_DISPLAYED)
        self.assertEqual(u.record_click("ca", "dog"), Status.NOT_CANDIDATE)
        self.assertEqual(u.record_typed("car", "cart"), Status.OK)
        e = u.table.find(u.trie.find_node("car").node_id, u.trie.find_node("cart").word_id)
        self.assertEqual((e.s.shown, e.s.picked), (1.0, 1.0))

        for _ in range(20):
            u.suggest("c", 3)
            self.assertEqual(u.record_click("c", "car"), Status.OK)
        ca = u.trie.find_node("ca")
        prior_car = u.prior(ca, u.trie.find_node("car"))
        prior_cat = u.prior(ca, u.trie.find_node("cat"))
        self.assertGreater(prior_car, 0.5)
        self.assertGreater(prior_car, prior_cat)
        u.set_config(u.cfg.copy(depth=-1))
        self.assertAlmostEqual(u.prior(ca, u.trie.find_node("car")), u.cfg.r0)

        before = u.table.count
        self.assertEqual(u.delete("car"), Status.OK)
        self.assertLess(u.table.count, before)
        self.assertEqual(u.delete("car"), Status.NOT_FOUND)


class TestSimulation(unittest.TestCase):
    def test_reproducible(self):
        cfg = UCBConfig()
        a = run_simulation(cfg, 2000, 1000)
        b = run_simulation(cfg, 2000, 1000)
        self.assertEqual(len(a), 4)
        self.assertEqual(a[3].hit_at_k, b[3].hit_at_k)
        for r in a:
            self.assertTrue(0.0 <= r.hit_at_k <= 1.0)


if __name__ == "__main__":
    unittest.main()
