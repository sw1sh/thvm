"""A second assign to a pending one writes the state the first left, as tinygrad's AFTER chain
(tensor.py:259-270, `self.uop.after(self.uop.store(x))` over the first write's AFTER).  thvm wrote both
into the bare buffer, with nothing ordering the first write before the second unless the second's value
read it, so after `a.assign(b + 1); v1 = a * 3; a.assign(b + 100)` a realize of a and v1 together could
fire the first write last and leave a == 11.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_assign_chain.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor


class TestAssignChain(unittest.TestCase):
    def test_second_write_lands_last(self):
        a = Tensor.ones(4).realize()
        b = Tensor.full((4,), 10.).realize()
        a.assign(b + 1)
        v1 = a * 3
        a.assign(b + 100)
        Tensor.realize(a, v1)
        self.assertEqual(a.tolist(), [110.0] * 4)
        self.assertEqual(v1.tolist(), [33.0] * 4)

    def test_reads_between_three_writes(self):
        a = Tensor.zeros(4).realize()
        a.assign(Tensor.full((4,), 1.))
        v1 = a * 2
        a.assign(Tensor.full((4,), 2.))
        v2 = a * 2
        a.assign(Tensor.full((4,), 3.))
        Tensor.realize(a, v2, v1)
        self.assertEqual([a.tolist(), v1.tolist(), v2.tolist()], [[3.0] * 4, [2.0] * 4, [4.0] * 4])

    def test_write_after_a_view_write(self):
        a = Tensor.zeros(4).realize()
        a[0:2].assign(Tensor.ones(2))
        v = a * 1
        a.assign(Tensor.full((4,), 5.))
        Tensor.realize(a, v)
        self.assertEqual([a.tolist(), v.tolist()], [[5.0] * 4, [1.0, 1.0, 0.0, 0.0]])

    def test_chained_write_only_through_the_dst(self):
        # The first write is reachable only as the second's destination: it still compiles and
        # fires, and the second lands over it.
        a = Tensor.zeros(4).realize()
        b = Tensor.full((4,), 3.).realize()
        a.assign(b * 2)
        a.assign(Tensor([1., 2., 3., 4.]))
        self.assertEqual(a.tolist(), [1.0, 2.0, 3.0, 4.0])

    def test_inplace_ops_chain(self):
        a = Tensor.ones(4).realize()
        a += 1
        a *= 3
        a -= 2
        self.assertEqual(a.tolist(), [4.0] * 4)

    def test_clone_chain_read_three_times(self):
        # Each clone reads the one before three times.  Every pending write took its own realize
        # iteration, and each walked all paths through the writes below it: exponential.
        half, zero, one = (Tensor(np.full(4, v, np.float32)) for v in (0.5, 0.0, 1.0))
        x = Tensor(np.full(4, 2.0, np.float32))
        for _ in range(32):
            x = (x * half + x * half + x * zero + one).clone()
        self.assertEqual(x.tolist(), [34.0] * 4)

    def test_clone_chain_then_mask(self):
        # A pass that fails after caching a node's kernel output rewinds the output's tid, and the
        # next pass reissues it: the stale cache entry bound the mask to a clone's output.
        b = np.random.default_rng(0).uniform(-3, 3, (3, 4)).astype(np.float32)
        x = Tensor(b)
        for _ in range(5):
            x = (x * 1).clone()
        mask = Tensor._tri(4, 4, 1).logical_not()
        got = (mask & x.unsqueeze(1).eq(x.unsqueeze(2))).sum(2)
        self.assertEqual(got.tolist(), [[1] * 4] * 3)


if __name__ == "__main__":
    unittest.main()
