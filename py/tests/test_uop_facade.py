"""tinygrad's Tensor.uop (tensor.py, uop/ops.py) over thvm's term, as tinygrad's test/runtime/test_assign.py
reads it: an in-place assign keeps `x.uop.base.realized` the same Buffer, a view's base is its buffer,
an unrealized value's base op names its computation in tinygrad's Ops, Tensor(buf_uop) wraps a buffer,
`t.uop = t.uop.after(t.uop.store(v))` writes v into t, and one after() takes several stores.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_uop_facade.py -q
"""
import unittest

import helpers  # noqa: F401
from thvm import Tensor, Variable, dtypes
from thvm.uop.ops import Ops, UOp


class TestUOpFacade(unittest.TestCase):
    def test_an_assign_keeps_its_buffer(self):
        x = Tensor([0.0]).realize()
        buf = x.uop.base.realized
        for _ in range(3):
            x += 1
        x.realize()
        self.assertEqual(x.item(), 3)
        self.assertIs(x.uop.base.realized, buf)

    def test_a_slice_assign_keeps_its_buffer(self):
        x = Tensor([0, 0]).realize()
        buf = x.uop.base.realized
        x[0] += 1
        x.realize()
        self.assertEqual(x.tolist(), [1, 0])
        self.assertIs(x.uop.base.realized, buf)

    def test_two_buffers_differ(self):
        a, b = Tensor([1., 2.]).realize(), Tensor([1., 2.]).realize()
        self.assertIsNot(a.uop.base.realized, b.uop.base.realized)

    def test_a_view_shares_its_base(self):
        a = Tensor([[1., 2.], [3., 4.]]).realize()
        p = a.permute(1, 0)
        self.assertIs(p.uop.base.op, Ops.BUFFER)
        self.assertIs(p.uop.base.realized, a.uop.base.realized)

    def test_an_unrealized_value_names_its_op(self):
        a = Tensor([1, 2, 3, 4]).contiguous().realize()
        self.assertIs((a + a).uop.base.op, Ops.ADD)
        self.assertIs(a.reshape(2, 2).sum(axis=0).uop.base.op, Ops.REDUCE)
        self.assertIs(a.float().uop.base.op, Ops.CAST)
        self.assertIs(Tensor(5).reshape(1, 1).expand(2, 2).uop.base.op, Ops.CONST)
        self.assertIs(a.reshape(2, 2).permute(1, 0).contiguous().uop.base.op, Ops.STAGE)
        self.assertIsNone((a + a).uop.base.realized)
        self.assertFalse((a + a).uop.base.is_realized)
        self.assertTrue(a.uop.base.is_realized)

    def test_a_tensor_of_a_buffer_uop_writes_that_buffer(self):
        a, b = [Tensor(Tensor([0]).realize().uop.buf_uop) for _ in range(2)]
        Tensor.realize(a.contiguous().assign(1), b.contiguous().assign(2))
        self.assertEqual((a + b).item(), 3)

    def test_after_a_store_is_an_assign(self):
        t = Tensor.zeros(4).contiguous().realize()
        t.uop = t.uop.after(t.uop.store((t + 1).uop))
        self.assertEqual(t.tolist(), [1., 1., 1., 1.])

    def test_after_a_store_through_a_view_writes_the_view(self):
        t = Tensor.zeros(6).contiguous().realize()
        t.uop = t.uop.after(t[:3].uop.after(t[:3].uop.store(Tensor.ones(3).uop)))
        self.assertEqual(t.tolist(), [1., 1., 1., 0., 0., 0.])

    def test_after_two_stores_runs_both(self):
        a, b, c = Tensor.zeros(10).contiguous(), Tensor.zeros(10).contiguous(), Tensor.ones(10).contiguous()
        Tensor.realize(a, b, c)
        a = Tensor(a.uop.after(a.uop.store(c.uop), b.uop.store(c.uop)))
        self.assertEqual(a.tolist(), [1.0] * 10)
        self.assertEqual(b.tolist(), [1.0] * 10)

    def test_after_a_store_of_another_size_runs_it(self):
        full, head = Tensor.zeros(2).contiguous(), Tensor.zeros(1).contiguous()
        full_src, head_src = Tensor([1.0, 2.0]).contiguous(), Tensor([3.0]).contiguous()
        Tensor.realize(full, head, full_src, head_src)
        head = Tensor(head.uop.after(head.uop.store(head_src.uop), full.uop.store(full_src.uop)))
        self.assertEqual(head.tolist(), [3.0])
        self.assertEqual(full.tolist(), [1.0, 2.0])

    def test_contiguous_backward_is_its_own_op(self):
        t = Tensor([[1, 2], [3, 4]]).contiguous().realize()
        cb = t.contiguous_backward()
        self.assertIs(cb.uop.base.op, Ops.CONTIGUOUS_BACKWARD)
        cb[:, 1:2].assign(Tensor.ones(2, 1, dtype=dtypes.int).contiguous().realize())
        self.assertEqual(cb.tolist(), [[1, 1], [3, 1]])

    def test_a_gradient_through_contiguous_backward_is_unchanged(self):
        x = Tensor([[1.0, 2.0], [3.0, 4.0]])
        w = Tensor([[5.0, 6.0], [7.0, 8.0]])
        (x.permute(1, 0).contiguous_backward() * w).sum().backward()
        self.assertEqual(x.grad.tolist(), [[5.0, 7.0], [6.0, 8.0]])

    def test_a_bound_variable_is_a_uop(self):
        self.assertIsInstance(Variable("i", 0, 4).bind(2), UOp)
        self.assertEqual(Variable("i", 0, 4).bind(2) + 1, 3)

    def test_a_const_uop_casts(self):
        self.assertEqual(Tensor(UOp.const(2.0).cast(dtypes.int32)).item(), 2)


if __name__ == "__main__":
    unittest.main()
