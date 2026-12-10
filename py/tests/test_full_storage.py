"""A full has storage, as tinygrad's Tensor.full is a store into an ALLOC (mixin/creation.py full): realize()
gives it a buffer, and a write through a view of it lands in it.  thvm's full stayed a bufferless constant,
so `a = Tensor.zeros(4).realize(); a[0:2].assign(x)` dropped the write, silently, realized or not.  thvm
keeps a full a lazy constant until it needs the storage.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_full_storage.py -q
"""
import unittest

import helpers  # noqa: F401
from thvm import GlobalCounters, Tensor, dtypes


class TestFullStorage(unittest.TestCase):
    def test_realize_gives_a_buffer(self):
        # tinygrad 365f87a8a: one kernel storing 3 floats.
        GlobalCounters.reset()
        a = Tensor.ones(3).realize()
        self.assertEqual((GlobalCounters.kernel_count, GlobalCounters.global_mem), (1, 12))
        self.assertEqual(a.tolist(), [1.0, 1.0, 1.0])
        self.assertEqual(Tensor.full((3,), 2, dtype=dtypes.int32).realize().tolist(), [2, 2, 2])

    def test_equal_fulls_realized_together_own_their_buffers(self):
        # tinygrad's fulls are stores into ALLOCs of their own, one kernel each; py's equal fulls are one
        # constant node, which one realize computed once into one buffer the two then shared.
        a, b = Tensor.full((3,), 7.0), Tensor.full((3,), 7.0)
        GlobalCounters.reset()
        a.realize(b)
        self.assertEqual(GlobalCounters.kernel_count, 2)
        a.assign(Tensor([1.0, 2.0, 3.0])).realize()
        self.assertEqual(b.tolist(), [7.0, 7.0, 7.0])
        self.assertEqual(a.tolist(), [1.0, 2.0, 3.0])

    def test_view_of_a_full_realized_then_written(self):
        v = Tensor.zeros(4).reshape(2, 2).realize()
        v[0].assign(Tensor([1.0, 2.0]))
        self.assertEqual(v.tolist(), [[1.0, 2.0], [0.0, 0.0]])

    def test_view_write_into_a_realized_full(self):
        a = Tensor.zeros(4).realize()
        a[0:2].assign(Tensor.ones(2))
        self.assertEqual(a.tolist(), [1.0, 1.0, 0.0, 0.0])

    def test_view_write_into_a_lazy_full(self):
        a = Tensor.zeros(2, 3)
        a[:, 1].assign(Tensor([7.0, 8.0]))
        a[1:, :1].assign(Tensor([[9.0]]))
        self.assertEqual(a.tolist(), [[0.0, 7.0, 0.0], [9.0, 8.0, 0.0]])

    def test_setitem_into_a_lazy_full(self):
        a = Tensor.zeros(4)
        a[1] = 5.0
        self.assertEqual(a.tolist(), [0.0, 5.0, 0.0, 0.0])

    def test_setitem_into_a_view_of_a_lazy_full_is_the_view_s(self):
        # tinygrad replaces an unrealized tensor's value on setitem (tensor.py:518-520), so the full
        # keeps its own.
        a = Tensor.zeros(4)
        v = a[0:2]
        v[0] = 3.0
        self.assertEqual(v.tolist(), [3.0, 0.0])
        self.assertEqual(a.tolist(), [0.0, 0.0, 0.0, 0.0])

    def test_assign_into_a_value_copies_a_buffer(self):
        # tinygrad's test_assign_from_unrealized_tensor_does_not_alias: an assign into a value with
        # no buffer takes a copy of x's (tensor.py:256), so the second assign leaves a alone.
        a = Tensor.full((4,), 7.).realize()
        b = Tensor.ones(4) * 1
        b.assign(a)
        b.assign(Tensor.zeros(4))
        b.realize()
        self.assertEqual(a.tolist(), [7.0] * 4)
        self.assertEqual(b.tolist(), [0.0] * 4)

    def test_unbuffered_full_stays_lazy(self):
        GlobalCounters.reset()
        Tensor.full((3,), 2.0, buffer=False).realize()
        Tensor.arange(4).realize()
        self.assertEqual(GlobalCounters.kernel_count, 0)


if __name__ == "__main__":
    unittest.main()
