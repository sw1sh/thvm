"""assign() broadcasts x to self's shape, as tinygrad's (tensor.py:240-242), and a self assign is a no-op.

A whole assign took x's shape as it came, so `a.assign(b)` with b of shape (5,) into a (3, 5) buffer
wrote nothing (tinygrad test/runtime/test_assign.py test_assign_shape_broadcast).

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_assign_broadcast.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import GlobalCounters, Tensor


class TestAssignBroadcast(unittest.TestCase):
    def test_row_into_matrix(self):
        for b in ([1., 2., 3., 4., 5.], [[1., 2., 3., 4., 5.]]):
            a = Tensor.zeros(3, 5).contiguous().realize()
            a.assign(Tensor(b))
            np.testing.assert_array_equal(a.realize().numpy(), [[1., 2., 3., 4., 5.]] * 3)

    def test_second_assign_broadcasts(self):
        a = Tensor.zeros(2, 3).contiguous().realize()
        a.assign(a + 1)
        a.assign(Tensor([[7.], [8.]]))
        np.testing.assert_array_equal(a.numpy(), [[7.] * 3, [8.] * 3])

    def test_incompatible_shape_raises(self):
        a = Tensor.zeros(3, 5).contiguous().realize()
        with self.assertRaises(ValueError):
            a.assign(Tensor([1., 2., 3.]))

    def test_assign_through_a_repeating_view_raises(self):
        # One element would take several values (tinygrad test_expand_view_invalid_assign_raises and
        # test_overlapping_unfold_assignment at 3f62a5df); it left the buffer alone without a word.
        a = Tensor.ones(1, 4).contiguous().realize()
        for v in (a.expand(4, 4), a.expand(4, 4).reshape(16), a.expand(4, 4)[1:3]):
            with self.assertRaises(RuntimeError):
                v.assign(Tensor.zeros(*v.shape))
        w = Tensor([0, 1, 2]).realize().unfold(0, 2, 1)
        with self.assertRaises(RuntimeError):
            w.assign(w + 1)
        np.testing.assert_array_equal(a.numpy(), [[1.] * 4])

    def test_expand_that_repeats_nothing_assigns(self):
        # A broadcast constant views no buffer, so an assign initializes it.
        c = Tensor([1., 2.]).const_like(3)
        c.assign(Tensor([5., 6.]))
        np.testing.assert_array_equal(c.numpy(), [5., 6.])

    def test_self_assign_is_a_noop(self):
        a = Tensor([1., 2.]).contiguous().realize()
        GlobalCounters.reset()
        a.assign(a).realize()
        self.assertEqual(GlobalCounters.kernel_count, 0)
        np.testing.assert_array_equal(a.numpy(), [1., 2.])


if __name__ == "__main__":
    unittest.main()
