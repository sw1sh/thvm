"""assign() into a view stores through the view, as tinygrad's AFTER(buffer, STORE(view, x))
(tensor.py:236-274): only the view's elements are written, every view of the buffer reads past the
write, and the gradient is tinygrad's partial_store_gradient (mixin/gradient.py:52-63).  The
gradient tests port test/runtime/test_after.py."""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import GlobalCounters, Tensor


class TestViewAssignAfter(unittest.TestCase):

    def test_writes_only_the_view(self):
        n = 1 << 20
        t = Tensor.zeros(n).contiguous().realize()
        src = Tensor([1.0, 2.0, 3.0, 4.0]).realize()
        GlobalCounters.reset()
        t[5:9].assign(src).realize()
        # The where form read and wrote all n elements; the store moves the four.
        self.assertLess(GlobalCounters.global_mem, n)
        got = t.numpy()
        np.testing.assert_array_equal(got[5:9], [1, 2, 3, 4])
        self.assertEqual(float(np.abs(got).sum()), 10.0)

    def test_strided_views(self):
        x = np.arange(12, dtype=np.float32).reshape(3, 4)
        for view, ref in ((lambda t: t[:, 1], lambda a: a[:, 1]),
                          (lambda t: t.permute(1, 0)[2:], lambda a: a.T[2:]),
                          (lambda t: t.flip(1)[1:, :2], lambda a: a[:, ::-1][1:, :2])):
            with self.subTest(ref=ref):
                t = Tensor(x).realize()
                want = x.copy()
                v = np.full(ref(want).shape, -1.0, np.float32)
                ref(want)[...] = v
                view(t).assign(Tensor(v)).realize()
                np.testing.assert_array_equal(t.numpy(), want)

    def test_overlapping_writes_in_order(self):
        t = Tensor.zeros(6).contiguous().realize()
        t[0:3].assign(1.0)
        t[1:4].assign(2.0)
        t[2:3].assign(t[0:1] + 5.0)
        np.testing.assert_array_equal(t.numpy(), [1, 2, 6, 2, 0, 0])

    def test_view_of_a_view(self):
        t = Tensor.zeros(4, 4).contiguous().realize()
        row = t[1]
        row[1:3].assign(Tensor([7.0, 8.0]))
        np.testing.assert_array_equal(row.numpy(), [0, 7, 8, 0])
        np.testing.assert_array_equal(t.numpy()[1], [0, 7, 8, 0])
        self.assertEqual(float(t.sum().item()), 15.0)

    def test_after_dependency_gradient(self):
        x = Tensor([2.0, 3.0])
        y = x.clone()
        y[:1].assign(0)
        # Only the untouched element depends on x.
        self.assertEqual(y.sum().gradient(x)[0].tolist(), [0.0, 1.0])

    def test_view_assign_gradient(self):
        for view, expected in ((lambda t: t.reshape(3, 2)[1:], [[1., 1., 0.], [0., 0., 0.]]),
                               (lambda t: t.permute(1, 0)[1:], [[1., 0., 0.], [1., 0., 0.]]),
                               (lambda t: t.flip((0, 1))[:1], [[1., 1., 1.], [0., 0., 0.]])):
            with self.subTest(expected=expected):
                x = Tensor([[1., 2., 3.], [4., 5., 6.]])
                y = x.clone()
                v = Tensor.full(view(y).shape, 7.)
                view(y).assign(v)
                gx, gv = y.sum().gradient(x, v)
                self.assertEqual(gx.tolist(), expected)
                self.assertEqual(gv.tolist(), Tensor.ones(v.shape).tolist())


if __name__ == "__main__":
    unittest.main()
