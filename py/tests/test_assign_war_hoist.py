"""A read of a buffer's prior state under the same realize root as a write that supersedes it reads the
prior state, the value tinygrad's test_assign intends (test_assign.py:183-197 and 820-843, whose TODOs mark
that tinygrad raises "cycle detected" there instead).  realize_waves_hoist copies the read in an earlier
root of the bundle; thvm read the written state, silently.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_assign_war_hoist.py -q
"""
import unittest

import helpers  # noqa: F401
from thvm import Tensor


class TestAssignWarHoist(unittest.TestCase):
    def test_diamond(self):
        a = Tensor.ones(4).contiguous().realize()
        times_a = a * 3
        a.assign(Tensor.full((4,), 2.).contiguous())
        self.assertEqual((a + (times_a - 1)).tolist(), [4.0] * 4)

    def test_read_before_two_assigns(self):
        g = Tensor.full((2,), 4.0).realize()
        before = g + 1
        g.assign(0.0)
        g.assign(g + 4)
        self.assertEqual((before + g).tolist(), [9.0, 9.0])

    def test_read_between_two_assigns(self):
        a = Tensor.ones(4).realize()
        b = Tensor.full((4,), 10.).realize()
        a.assign(b + 1)
        v1 = a * 3
        a.assign(b + 100)
        self.assertEqual((a + v1).tolist(), [143.0] * 4)
        self.assertEqual(a.tolist(), [110.0] * 4)

    def test_two_reads_between_three_assigns(self):
        a = Tensor.zeros(4).realize()
        first = a + 100
        a.assign(Tensor([1., 2., 0., 0.]))
        second = a + 0
        a.assign(a + 10)
        self.assertEqual((first + second + a).tolist(), [112.0, 114.0, 110.0, 110.0])

    def test_read_before_slice_assign(self):
        a = Tensor.ones(4).realize()
        before = a * 3
        a[0:2].assign(Tensor.full((2,), 2.))
        self.assertEqual((a + (before - 1)).tolist(), [4.0, 4.0, 3.0, 3.0])

    def test_view_of_the_prior_state(self):
        a = Tensor([1., 2.]).realize()
        old = a.reshape(1, 2)
        a.assign(Tensor([10., 20.]))
        self.assertEqual((a.reshape(1, 2) + old).tolist(), [[11.0, 22.0]])

    def test_buffer_of_the_prior_state(self):
        a = Tensor([1., 2.]).realize()
        old = a.reshape(1, 2).reshape(2)
        a.assign(Tensor([10., 20.]))
        self.assertEqual((a + old).tolist(), [11.0, 22.0])

    def test_both_realized_together(self):
        a = Tensor([1., 2.]).realize()
        old = a * 1.5
        a.assign(Tensor([10., 20.]))
        out = a + old
        Tensor.realize(out, a)
        self.assertEqual([out.tolist(), a.tolist()], [[11.5, 23.0], [10.0, 20.0]])

    def test_read_inside_the_write(self):
        # The write's own src reads the prior state before its store: no copy, and the flip
        # reads every element before any is written.
        a = Tensor([1., 2.]).realize()
        a.assign(a * 2 + a.flip(0)).realize()
        self.assertEqual(a.tolist(), [4.0, 5.0])


if __name__ == "__main__":
    unittest.main()
