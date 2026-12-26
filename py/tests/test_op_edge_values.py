"""Edge values of composite ops, as tinygrad's at 3f62a5df: normalize by an infinite norm, a pad or
pad_to with -0.0, masked_select's fill in the tensor's dtype, RMSNorm and BatchNorm beside a half
dtype, nll_loss of one example, an advanced setitem's broadcast, no gradient through an int, unfold on
an empty axis, and padding "same" beside a tuple stride of ones.  Each value case runs on both CPU
routes (the C JIT and the UOp walker) in child processes, but for a half's, which the CPU only walks.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_op_edge_values.py -q
"""
import math
import unittest

import numpy as np

import helpers
from thvm import Tensor, dtypes, nn
from thvm.helpers import Context

X = np.random.default_rng(3).standard_normal((5, 7)).astype(np.float32)


def _eq(got, want):
    np.testing.assert_array_equal(got, want)


def case_normalize_by_an_infinite_norm():
    # tinygrad test_normalize (test/runtime/test_ops.py): the largest or smallest magnitude.
    for p, pick in ((math.inf, np.max), (-math.inf, np.min)):
        want = X / np.maximum(pick(np.abs(X), axis=1, keepdims=True), 1e-12)
        np.testing.assert_allclose(Tensor(X).normalize(p=p).numpy(), want, rtol=1e-6)


def case_pad_with_negative_zero():
    # tinygrad test_pad_negative_zero: 1 / -0.0 is -inf.
    got = (1 / Tensor([[2.0, 4.0]]).pad(((1, 0), (0, 1)), value=-0.0)).numpy()
    _eq(got, np.array([[-np.inf] * 3, [0.5, 0.25, -np.inf]], np.float32))
    _eq((1 / Tensor([1.0]).pad_to(2, value=-0.0)).numpy(), np.array([1, -np.inf], np.float32))
    _eq(Tensor([1.0]).pad_to(2).numpy(), np.array([1, 0], np.float32))
    for v in (0.5, math.nan):
        _eq(Tensor([1], dtype=dtypes.int32).pad_to(2, value=v).numpy(), np.array([1, v], np.float32))


def case_masked_select_fill_keeps_the_dtype():
    # tinygrad test_masked_select_float_fill: a float fill took an int through f32.
    x = Tensor([2**25 + 1, -1], dtype=dtypes.int32)
    got = x.masked_select(x > 0, size=2, fill_value=0.0)
    assert got.dtype == dtypes.int32
    _eq(got.numpy(), [2**25 + 1, 0])


def case_nll_loss_unbatched():
    # tinygrad test_nll_loss_unbatched.
    _eq(Tensor([-0.5, -2.0]).nll_loss(Tensor(1)).numpy(), 2.0)


def case_advanced_setitem_broadcasts_to_the_target():
    # tinygrad test_setitem_tensor_indexing_broadcast.
    t = Tensor.zeros(3, dtype=dtypes.int32).contiguous()
    t[Tensor([0, 1, 2])] = Tensor([[7, 8, 9]], dtype=dtypes.int32)
    _eq(t.numpy(), [7, 8, 9])
    try:
        t[Tensor([0])] = Tensor([1, 2], dtype=dtypes.int32)
    except ValueError:
        return
    raise AssertionError("two values went to one element")


def case_no_gradient_through_an_int():
    # tinygrad test_cast_gradient: 1 from x, none from the int and the bool.
    x = Tensor([-1.3, 0.4, 2.6])
    z = (x + (2 * x).cast(dtypes.int32).float() + (2 * x).cast(dtypes.bool).float()).sum()
    _eq(z.gradient(x)[0].numpy(), [1.0, 1.0, 1.0])


ROUTE_CASES = [(n[5:], f) for n, f in sorted(globals().items()) if n.startswith("case_")]


class TestBothRoutes(helpers.BothRoutes, unittest.TestCase):
    MODULE = "test_op_edge_values"
    ROUTE_CASES = ROUTE_CASES


class TestHalf(unittest.TestCase):
    # The CPU compiles no half kernel (docs/NN/dtypes.md): the walker is its only route.
    def test_rmsnorm(self):
        # The weight multiplies in f32; the result is x's dtype.
        w = np.array([1.1, 0.3, 2.7], np.float32)
        h = np.array([[1.5, -2.25, 0.75]], np.float16)
        norm = nn.RMSNorm(3)
        norm.weight.assign(Tensor(w)).realize()
        got = norm(Tensor(h, dtype=dtypes.float16))
        assert got.dtype == dtypes.float16
        f = h.astype(np.float32)
        want = f / np.sqrt((f * f).mean(-1, keepdims=True) + 1e-6) * w
        np.testing.assert_allclose(got.numpy(), want.astype(np.float16), rtol=1e-3)

    def test_batchnorm_running_stats(self):
        # tinygrad test_batchnorm_mixed_precision_running_stats.
        with Context(TRAINING=1):
            bn = nn.BatchNorm(1, momentum=0.5)
            bn.running_mean = Tensor.zeros(1, dtype=dtypes.float16)
            bn.running_var = Tensor.ones(1, dtype=dtypes.float16)
            bn(Tensor([[1.0], [3.0]]))
            assert bn.running_mean.dtype == dtypes.float16
            _eq(bn.running_mean.numpy(), [1.0])
            _eq(bn.running_var.numpy(), [1.5])

    def test_gradient_through_a_half_cast(self):
        # tinygrad test_cast_gradient: 1 from x and 3 from the half.
        x = Tensor([-1.3, 0.4, 2.6])
        z = (x + (3 * x).cast(dtypes.float16).float()).sum()
        _eq(z.gradient(x)[0].numpy(), [4.0, 4.0, 4.0])


class TestGraphOnly(unittest.TestCase):
    def test_padding_nothing_is_the_tensor(self):
        t = Tensor([[1.0, 2.0]])
        self.assertIs(t.pad(((0, 0), (0, 0)), value=-0.0), t)
        self.assertEqual(Tensor([1], dtype=dtypes.int32).pad_to(2, value=-0.0).dtype, dtypes.int32)

    def test_unfold_on_an_empty_axis(self):
        # tinygrad test_unfold; the shapes are torch's.
        self.assertEqual(Tensor.zeros(0).unfold(0, 0, 1).shape, (1, 0))
        self.assertEqual(Tensor.zeros(2, 0, 3).unfold(1, 0, 5).shape, (2, 1, 3, 0))

    def test_conv2d_same_padding_with_a_tuple_stride(self):
        # tinygrad test_conv2d_same_padding_tuple_stride (test/null/test_nn.py).
        self.assertEqual(nn.Conv2d(1, 1, 3, stride=(1, 1), padding="same")(Tensor.ones(1, 1, 5, 5)).shape,
                         (1, 1, 5, 5))
        with self.assertRaises(ValueError):
            nn.Conv2d(1, 1, 3, stride=(1, 2), padding="same")


if __name__ == "__main__":
    unittest.main()
