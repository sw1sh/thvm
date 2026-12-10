"""contiguous() as tinygrad's (mixin/elementwise.py:59-66): a tensor that reads its whole buffer in order is
its own contiguous; anything else gets a lazy copy into a new buffer (tinygrad's STAGE), which runs when a
realize reaches it.  thvm realized contiguous() at once, so a read built before it and realized after it saw
the state realized early (test_assign.py:191-218).

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_contiguous_lazy.py -q
"""
import unittest

import helpers  # noqa: F401
from thvm import GlobalCounters, Tensor


class TestContiguousLazy(unittest.TestCase):
    def test_buffer_is_its_own_contiguous(self):
        a = Tensor([1.0, 2.0, 3.0]).realize()
        self.assertIs(a.contiguous(), a)

    def test_runs_when_realized(self):
        a = Tensor([1.0, 2.0, 3.0]).realize()
        GlobalCounters.reset()
        c = (a * 2).contiguous()
        self.assertEqual(GlobalCounters.kernel_count, 0)
        c.realize()
        self.assertEqual(GlobalCounters.kernel_count, 1)
        self.assertEqual(c.tolist(), [2.0, 4.0, 6.0])

    def test_a_view_gets_its_own_buffer(self):
        a = Tensor([[1.0, 2.0], [3.0, 4.0]]).realize()
        t = a.T.contiguous().realize()
        a.assign(Tensor([[0.0, 0.0], [0.0, 0.0]])).realize()
        self.assertEqual(t.tolist(), [[1.0, 3.0], [2.0, 4.0]])

    def test_a_view_of_it_reads_its_kernel(self):
        # sort ends in a flatten of its last stage: a root view of the stage's buffer.
        c = (Tensor([[1.0, 2.0], [3.0, 4.0]]) * 3).contiguous()
        self.assertEqual(c.flatten().tolist(), [3.0, 6.0, 9.0, 12.0])
        self.assertEqual(Tensor([[3.0, 1.0, 4.0, 2.0]]).sort(1)[0].tolist(), [[1.0, 2.0, 3.0, 4.0]])

    def test_lowered_once_then_its_buffer(self):
        # tinygrad's becomes_map: a contiguous() a realize lowered is that buffer in every live tensor.
        w = (Tensor([1.0, 2.0]) * 2).contiguous()
        GlobalCounters.reset()
        self.assertEqual((w + 1).tolist(), [3.0, 5.0])
        self.assertEqual(GlobalCounters.kernel_count, 2)
        GlobalCounters.reset()
        self.assertEqual((w * 3).tolist(), [6.0, 12.0])
        self.assertEqual(GlobalCounters.kernel_count, 1)

    def test_equal_fulls_get_their_own_buffers(self):
        # tinygrad's full has a buffer of its own (mixin/creation.py:83-86), which its contiguous() stands
        # for: two equal ones never share it, though their constants are one node.
        a, b = Tensor.full((3,), 7.0).contiguous(), Tensor.full((3,), 7.0).contiguous()
        a.realize(b)
        a.assign(Tensor([1.0, 2.0, 3.0])).realize()
        self.assertEqual(b.tolist(), [7.0, 7.0, 7.0])
        self.assertEqual(a.tolist(), [1.0, 2.0, 3.0])
        GlobalCounters.reset()
        Tensor.zeros(4, 4).contiguous().realize()
        self.assertEqual(GlobalCounters.kernel_count, 1)

    def test_a_view_write_lands_in_its_buffer(self):
        # tinygrad gives a pending contiguous() storage before a partial write (tensor.py:261-262).
        t = (Tensor([1.0, 2.0, 3.0, 4.0]) + 1).contiguous()
        s0 = t.sum()
        t[:2].assign(Tensor([0.0, 0.0]))
        self.assertEqual(t.tolist(), [0.0, 0.0, 4.0, 5.0])
        self.assertEqual(s0.item(), 14.0)

    def test_gradient_passes_through(self):
        x = Tensor([1.0, 2.0])
        (gx,) = (x.contiguous() * 3).sum().gradient(x)
        self.assertEqual(gx.tolist(), [3.0, 3.0])
        y = Tensor([1.0, 2.0])
        (gy,) = (y.contiguous_backward() * y).sum().gradient(y)
        self.assertEqual(gy.tolist(), [2.0, 4.0])

    # test_assign.py:191-197: tinygrad raises "cycle detected" there, marked TODO with this value.
    def test_diamond_contiguous(self):
        a = Tensor.ones(4).contiguous().realize()
        times_a = a * 3
        a.assign(Tensor.full((4,), 2.0))
        self.assertEqual((a.contiguous() + times_a - 1).tolist(), [4.0] * 4)

    # test_assign.py:213-218, which tinygrad computes.
    def test_diamond_both_contiguous(self):
        a = Tensor.ones(4).contiguous().realize()
        times_a = a * 3
        a.assign(Tensor.full((4,), 2.0))
        self.assertEqual((a.contiguous() + (times_a - 1).contiguous()).tolist(), [4.0] * 4)


if __name__ == "__main__":
    unittest.main()
