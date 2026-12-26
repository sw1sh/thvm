"""A number in a float64 graph keeps all 64 bits: the values and gradients are numpy's to a few ulps.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_f64_const.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor, TinyJit, dtypes

X = np.array([0.1, 0.7, 1.9, 2.3, -0.6, 3.1])
P = np.abs(X)


def f64(a) -> Tensor:
    return Tensor(np.asarray(a, np.float64), dtype=dtypes.float64)


def softmax(v):
    e = np.exp(v - v.max())
    return e / e.sum()


class TestFloat64Constants(unittest.TestCase):
    def check(self, t, want, tol=2e-14):
        self.assertEqual(t.dtype, dtypes.float64)
        np.testing.assert_allclose(t.numpy(), want, rtol=tol, atol=0 if tol == 0 else 1e-15)

    def test_arithmetic(self):
        x = f64(X)
        self.check(x * 0.1, X * 0.1, 0)
        self.check(x + 0.1, X + 0.1, 0)
        self.check(0.1 - x, 0.1 - X, 0)
        self.check(x / 3, X / 3)
        self.check(x.maximum(0.3), np.maximum(X, 0.3), 0)
        self.check(x.clamp(-0.3, 1.1), np.clip(X, -0.3, 1.1), 0)
        self.check((x > 1).where(x, 0.1), np.where(X > 1, X, 0.1), 0)

    def test_low_half_zero(self):
        """The low 32 bits of these are all zero, as those of 0.0 are."""
        x = f64(X)
        for c in (1.0, 2.0, 0.5, -1.5):
            self.check(x * c, X * c, 0)
            self.check(x + c, X + c, 0)
            self.check((x > c).where(x, c), np.where(X > c, X, c), 0)
            self.check(Tensor.full((3,), c, dtype=dtypes.float64).contiguous(), np.full(3, c), 0)

    def test_past_float32_range(self):
        x = f64(X)
        for c in (1e300, 1e-300, -1e39, 1e-46):
            self.check(x * c, X * c, 0)
            np.testing.assert_array_equal(Tensor.full((2,), c, dtype=dtypes.float64).numpy(), np.full(2, c))
        self.check((x * 1e300).clamp(-1e299, 1e299), np.clip(X * 1e300, -1e299, 1e299), 0)

    def test_fill(self):
        self.check(Tensor.full((2, 3), 0.1, dtype=dtypes.float64), np.full((2, 3), 0.1), 0)
        self.check(Tensor.full((2, 3), 0.1, dtype=dtypes.float64).contiguous(), np.full((2, 3), 0.1), 0)
        self.check(Tensor.arange(0, 1, 0.1, dtype=dtypes.float64), np.arange(10) * 0.1)
        self.check(f64(X).pad((1, 1), value=0.1), np.pad(X, 1, constant_values=0.1), 0)

    def test_convert(self):
        """A cast or bitcast of a constant folds."""
        c = Tensor.full((2,), 0.1, dtype=dtypes.float64)
        np.testing.assert_array_equal(c.bitcast(dtypes.int64).numpy(), np.full(2, 0.1).view(np.int64))
        np.testing.assert_array_equal(c.cast(dtypes.float32).numpy(), np.full(2, 0.1, np.float32))
        self.check(Tensor.full((2,), 0.1, dtype=dtypes.float32).cast(dtypes.float64), np.full(2, np.float32(0.1), np.float64), 0)
        i = Tensor.full((2,), 4607182418800017408, dtype=dtypes.int64)
        self.check(i.bitcast(dtypes.float64), np.ones(2), 0)

    def test_functions(self):
        x, p = f64(X), f64(P)
        self.check(x.exp(), np.exp(X))
        self.check(p.log(), np.log(P))
        self.check(x.sigmoid(), 1 / (1 + np.exp(-X)))
        self.check(x.tanh(), np.tanh(X))
        self.check(x.cos(), np.cos(X))
        self.check(p ** 0.3, P ** 0.3)
        self.check(2.7 ** x, 2.7 ** X)
        self.check(x.softmax(), softmax(X))
        self.check(x.log_softmax(), np.log(softmax(X)))

    def test_statistics(self):
        x = f64(X[:3])
        self.check(x.mean(), X[:3].mean())
        self.check(x.var(), X[:3].var(ddof=1))
        self.check(x.std(), X[:3].std(ddof=1))
        self.check(x.layernorm(), (X[:3] - X[:3].mean()) / np.sqrt(X[:3].var() + 1e-5))

    def test_gradients(self):
        s = softmax(X)
        for name, v, f, want in (
            ("scale", X, lambda t: t * 0.1, np.full(6, 0.1)),
            ("exp", X, lambda t: t.exp(), np.exp(X)),
            ("exp2", X, lambda t: t.exp2(), np.exp2(X) * np.log(2)),
            ("log", P, lambda t: t.log(), 1 / P),
            ("log2", P, lambda t: t.log2(), 1 / (P * np.log(2))),
            ("sin", X, lambda t: t.sin(), np.cos(X)),
            ("sqrt", P, lambda t: t.sqrt(), 0.5 / np.sqrt(P)),
            ("pow", P, lambda t: t ** 0.3, 0.3 * P ** -0.7),
            ("tanh", X, lambda t: t.tanh(), 1 - np.tanh(X) ** 2),
            ("mean", X[:3], lambda t: t.mean(), np.full(3, 1 / 3)),
            ("softmax", X, lambda t: t.softmax()[0], s[0] * (np.eye(6)[0] - s)),
        ):
            with self.subTest(name):
                t = f64(v)
                self.check(f(t).sum().gradient(t)[0], want, 1e-13)

    def test_gradient_through_a_slice_assignment(self):
        t, w = f64(X), f64([0.3, 0.7])
        z = t * 0.1
        z[1:3] = w * 0.3
        gt, gw = (z * f64(P)).exp().sum().gradient(t, w)
        v = X * 0.1
        v[1:3] = np.array([0.3, 0.7]) * 0.3
        g = np.exp(v * P) * P
        self.check(gw, g[1:3] * 0.3, 1e-13)
        g[1:3] = 0
        self.check(gt, g * 0.1, 1e-13)

    def test_jit(self):
        @TinyJit
        def step(t):
            return ((t * 0.1).exp() + 1e-3).realize()
        for k in range(4):
            self.check(step(f64(X + k)), np.exp((X + k) * 0.1) + 1e-3)

    def test_float32_is_unchanged(self):
        x = Tensor(X.astype(np.float32))
        np.testing.assert_array_equal((x * 0.1).numpy(), X.astype(np.float32) * np.float32(0.1))
        self.assertEqual((x * 1e300).dtype, dtypes.float32)
        self.assertTrue(np.isinf((x * 1e300).numpy()).all())


if __name__ == "__main__":
    unittest.main()
