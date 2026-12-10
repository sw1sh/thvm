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

    def test_self_assign_is_a_noop(self):
        a = Tensor([1., 2.]).contiguous().realize()
        GlobalCounters.reset()
        a.assign(a).realize()
        self.assertEqual(GlobalCounters.kernel_count, 0)
        np.testing.assert_array_equal(a.numpy(), [1., 2.])


if __name__ == "__main__":
    unittest.main()
