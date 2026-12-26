"""Matmuls over operand types, batch axes and layouts, against numpy.

Metal's and CUDA's matmul templates take only some operand types and layouts; a
matmul one of them declines must take the generic kernel and its launch.

    DEV=metal python -m pytest py/tests/test_matmul_dtypes.py
"""
import itertools
import unittest

import numpy as np

import helpers  # noqa: F401  (path setup)
from thvm import Tensor, dtypes

BATCHES = [(), (3,), (2, 2)]
SIZES = [(16, 24, 32), (16, 16, 12), (12, 16, 16)]   # M, N, K


class TestMatmulDtypes(unittest.TestCase):

    def _check(self, ta, tb):
        """A of type ta by B of type tb: 16-bit pairs multiply in ta, a
        quantized B decodes to ta, any other pair multiplies in float32."""
        r = np.random.default_rng(0)

        def operand(shape, t):
            # Small integers: exact in every type, and so are the sums in half.
            v = r.integers(-3, 4, shape).astype(np.float32)
            return v, Tensor(v).cast(t).realize()

        ta, tb = getattr(dtypes, ta), getattr(dtypes, tb)
        for batch, (m, n, k), swap in itertools.product(BATCHES, SIZES, ["", "a", "b", "ab"]):
            with self.subTest(batch=batch, mnk=(m, n, k), transposed=swap):
                a, x = operand(batch + ((k, m) if "a" in swap else (m, k)), ta)
                b, y = operand(batch + ((n, k) if "b" in swap else (k, n)), tb)
                if "a" in swap:
                    a, x = np.swapaxes(a, -1, -2), x.transpose(-1, -2)
                if "b" in swap:
                    b, y = np.swapaxes(b, -1, -2), y.transpose(-1, -2)
                if ta != tb:
                    t = ta if tb in (dtypes.int8, dtypes.fp8e4m3) else dtypes.float32
                    x, y = x.cast(t), y.cast(t)
                np.testing.assert_array_equal((x @ y).cast(dtypes.float32).numpy(), a @ b)

    def test_float32(self):
        self._check("float32", "float32")

    def test_half(self):
        self._check("float16", "float16")

    def test_bfloat16(self):
        self._check("bfloat16", "bfloat16")

    def test_float32_by_bfloat16(self):
        self._check("float32", "bfloat16")

    def test_half_by_float32(self):
        self._check("float16", "float32")

    def test_float32_by_int8(self):
        self._check("float32", "int8")

    def test_bfloat16_by_int8(self):
        self._check("bfloat16", "int8")

    def test_float32_by_fp8(self):
        self._check("float32", "fp8e4m3")

    def test_bfloat16_by_fp8(self):
        # The decoded B is freed after the matmul reads it; the float32 output
        # may by then own its buffer.
        self._check("bfloat16", "fp8e4m3")


class TestSumDtype(unittest.TestCase):
    """matmul(x, dtype) sums the products in dtype and returns it (tinygrad mixin/op.py:389-415 at
    3f62a5df), with tinygrad's values."""

    def check(self, out, dtype, want):
        self.assertEqual(out.dtype, dtype)
        np.testing.assert_array_equal(out.numpy(), want)

    def test_half_sums_past_its_largest_value(self):
        a, b = Tensor.full((9, 10), 300.0, dtype=dtypes.float16), Tensor.full((10, 11), 200.0, dtype=dtypes.float16)
        self.check(a.matmul(b, dtype=dtypes.float32), dtypes.float32, np.full((9, 11), 600000.0))
        self.check(a.dot(b, dtype=dtypes.float32), dtypes.float32, np.full((9, 11), 600000.0))
        self.assertEqual((a @ b).dtype, dtypes.float16)
        self.assertTrue(np.isinf((a.contiguous() @ b.contiguous()).realize().float().numpy()).all())

    def test_an_int_product_wraps_only_in_its_own_dtype(self):
        a, b = Tensor([[100, 100]], dtype=dtypes.int8), Tensor([[2], [1]], dtype=dtypes.int8)
        self.check(a.matmul(b, dtype=dtypes.int32), dtypes.int32, [[300]])
        self.check(a @ b, dtypes.int8, [[44]])

    def test_vectors_and_batches(self):
        a = Tensor(np.arange(6, dtype=np.float32).reshape(2, 3))
        v = Tensor(np.array([1, 2, 3], dtype=np.float32))
        x, y = np.arange(6.0).reshape(2, 3), np.array([1.0, 2.0, 3.0])
        self.check(a.matmul(v, dtype=dtypes.float64), dtypes.float64, x @ y)
        self.check(a.unsqueeze(0).matmul(a.T, dtype=dtypes.float64), dtypes.float64, (x @ x.T)[None])

    def test_a_narrower_dtype(self):
        a, b = Tensor([[1.5, 2.5]]), Tensor([[2.0], [4.0]])
        self.check(a.matmul(b, dtype=dtypes.int32), dtypes.int32, [[13]])

    def test_the_gradient_keeps_the_operands_dtype(self):
        a, b = Tensor([[1.0, 2.0]], dtype=dtypes.float16), Tensor([[3.0], [4.0]], dtype=dtypes.float16)
        grad, = a.matmul(b, dtype=dtypes.float32).sum().gradient(a)
        self.check(grad, dtypes.float16, [[3.0, 4.0]])


if __name__ == "__main__":
    unittest.main()
