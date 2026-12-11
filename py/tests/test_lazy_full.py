"""Tensor.full, zeros and ones are lazy constants, as tinygrad's Tensor(v).reshape(1s).expand(shape)
(mixin/creation.py full), not host buffers filled in numpy.  backward() makes a float one a leaf, as
tinygrad's backward sees every in-scope float tensor (tensor.py:457-460), so a Tensor.ones weight
gets its .grad; an assign into one initializes it (tensor.py:253-256).

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_lazy_full.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import GlobalCounters, Tensor, dtypes

X = np.array([[1.0, -2.0, 3.0], [0.5, 4.0, -1.0]], np.float32)


class TestLazyFull(unittest.TestCase):
    def test_ones_weight_gets_grad(self):
        w = Tensor.ones(3)
        (Tensor(X) * w).sum().backward()
        np.testing.assert_allclose(w.grad.numpy(), X.sum(0), rtol=1e-6)

    def test_zeros_bias_gets_grad(self):
        b = Tensor.zeros(3)
        ((Tensor(X) + b) ** 2).sum().backward()
        np.testing.assert_allclose(b.grad.numpy(), (2 * X).sum(0), rtol=1e-6)

    def test_backward_realizes_no_full_off_the_loss_graph(self):
        # tinygrad's backward differentiates the in-scope tensors of the loss graph (tensor.py:537-540)
        # and realizes nothing: a full the loss never reads stays lazy, and one assigned to since
        # (BatchNorm's running statistics) keeps its write pending.
        x = Tensor(X)
        unused = Tensor.ones(4)
        state = Tensor.zeros(3)
        state.assign(state * 0.5 + x.sum(0))
        loss = (x * x).sum()
        k = GlobalCounters.kernel_count
        loss.backward()
        self.assertEqual(GlobalCounters.kernel_count, k)
        np.testing.assert_allclose(x.grad.numpy(), 2 * X, rtol=1e-6)
        np.testing.assert_allclose(state.numpy(), X.sum(0), rtol=1e-6)
        np.testing.assert_array_equal(unused.numpy(), np.ones(4, np.float32))

    def test_backward_leaves_an_assigned_full_pending(self):
        # An assigned full is a pending write, no longer a full: backward realizes none of it even
        # when the loss reads it.  A realized one written again is the optimizer's BatchNorm buffer.
        x = Tensor(X)
        state = Tensor.zeros(2, 3).realize()
        state.assign(x * 2)
        state.assign(state + 1)
        loss = (x * state).sum()
        k = GlobalCounters.kernel_count
        loss.backward()
        self.assertEqual(GlobalCounters.kernel_count, k)
        np.testing.assert_allclose(state.numpy(), X * 2 + 1, rtol=1e-6)

    def test_assign_initializes(self):
        m = Tensor.zeros(2, 3)
        m.assign(Tensor(X) * 2)
        np.testing.assert_array_equal(m.numpy(), X * 2)
        m.assign(m + 1)
        np.testing.assert_array_equal(m.numpy(), X * 2 + 1)

    def test_values_and_dtypes(self):
        np.testing.assert_array_equal(Tensor.full((2, 2), 7).numpy(), np.full((2, 2), 7, np.int32))
        self.assertEqual(Tensor.full((2,), True).dtype, dtypes.bool)
        self.assertEqual(Tensor.ones(2).dtype, dtypes.float32)
        big = Tensor.full((2,), 2**40, dtype=dtypes.int64).numpy()
        np.testing.assert_array_equal(big, np.full(2, 2**40, np.int64))

    def test_wide_ints_stay_lazy_and_exact(self):
        # An int64 CONST holds 64 bits, so a full, scalar or arange past int32 builds no buffer.
        from thvm.tensor import _TH
        for t in (Tensor.full((2,), 2**40 + 3, dtype=dtypes.int64), Tensor(2**40 + 3),
                  Tensor.arange(2**33, 2**33 + 3)):
            self.assertTrue(_TH.term_reads_no_buffer(t.term))
        np.testing.assert_array_equal(Tensor.full((2,), -(2**40) - 3, dtype=dtypes.int64).numpy(),
                                      np.full(2, -(2**40) - 3, np.int64))
        x = Tensor(np.array([1, 2], np.int64))
        np.testing.assert_array_equal((x + 2**40).numpy(), np.array([1, 2], np.int64) + 2**40)
        # Past 2**53 a double cannot carry the value: a buffer holds it, exactly.
        np.testing.assert_array_equal((x + 2**60 + 1).numpy(), np.array([1, 2], np.int64) + 2**60 + 1)
        np.testing.assert_array_equal(Tensor.full((2,), 2**63 + 5, dtype=dtypes.uint64).numpy(),
                                      np.full(2, 2**63 + 5, np.uint64))


if __name__ == "__main__":
    unittest.main()
