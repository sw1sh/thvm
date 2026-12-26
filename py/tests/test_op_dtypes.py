"""Ops on integer, unsigned, bool, half and f64 inputs: the value and dtype of tinygrad 3f62a5df, with
numpy as the reference.  A sweep of every op over 13 dtypes found each of these wrong with no error.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_op_dtypes.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor, dtypes

INTS = ("int8", "uint8", "int16", "uint16", "int32", "uint32", "int64", "uint64")
UINTS = INTS[1::2]
HALVES = (dtypes.float16, dtypes.bfloat16)


def ints(vals, name):
    return Tensor(np.array(vals, dtype=name)).realize()


def host(t):
    """t's values, a half's through float32; a cast would hide an f64 kernel that computes in float32."""
    return (t.float() if t.dtype in HALVES else t).numpy()


class TestFloatOpsOfInts(unittest.TestCase):
    """An int or bool goes to float32 first; it stayed an int, so sqrt(3) was 1 and 1 / 2 was 0."""

    def test_unary(self):
        v = np.array([1, 2, 3, 5, 100])
        want = {"sqrt": np.sqrt, "log2": np.log2, "log": np.log, "log10": np.log10, "reciprocal": lambda x: 1 / x,
                "rsqrt": lambda x: 1 / np.sqrt(x), "atan": np.arctan, "asinh": np.arcsinh, "acosh": np.arccosh, "sin": np.sin}
        for name in INTS:
            for op, f in want.items():
                with self.subTest(op=op, dtype=name):
                    out = getattr(ints(v if op != "asinh" else v[:4], name), op)()
                    self.assertEqual(out.dtype, dtypes.float32)
                    np.testing.assert_allclose(out.numpy(), f((v if op != "asinh" else v[:4]).astype(np.float64)), rtol=2e-3, atol=1e-5)

    def test_exp2_and_signs(self):
        np.testing.assert_allclose(ints([-1, 0, 3], "int32").exp2().numpy(), [0.5, 1, 8])
        self.assertTrue(np.isnan(ints([-1], "int8").sqrt().numpy()[0]))
        self.assertEqual(ints([0], "int16").log().numpy()[0], -np.inf)

    def test_softmax(self):
        """x - max wraps in an unsigned dtype, and in int8 past 127, which is tinygrad's answer."""
        for name in INTS:
            v = np.array([[1, 2, 3], [100, 0 if name in UINTS else -100, 98]])
            e = np.exp(v - v.max(1, keepdims=True).astype(np.float64))
            for out, want in ((ints(v, name).softmax(), e / e.sum(1, keepdims=True)), (ints(v, name).log_softmax(), np.log(e / e.sum(1, keepdims=True)))):
                self.assertEqual(out.dtype, dtypes.float32)
                np.testing.assert_allclose(out.numpy(), want, rtol=1e-5, atol=1e-6)

    def test_bool(self):
        b = Tensor([True, False]).realize()
        np.testing.assert_allclose(b.sqrt().numpy(), [1, 0])
        np.testing.assert_allclose(b.exp2().numpy(), [2, 1])
        self.assertEqual(b.relu().dtype, dtypes.int32)
        np.testing.assert_allclose(b.elu().numpy(), [1, 0])


class TestMinimum(unittest.TestCase):
    """-max(-a, -b) wraps at an unsigned 0 and at a signed type's lowest value."""

    def test_pair_and_clip(self):
        for name in INTS:
            a, b = np.array([3, 0, 7, 2], name), np.array([0, 5, 7, 1], name)
            with self.subTest(dtype=name):
                np.testing.assert_array_equal(ints(a, name).minimum(ints(b, name)).numpy(), np.minimum(a, b))
                np.testing.assert_array_equal(ints(a, name).clip(1, 3).numpy(), np.clip(a, 1, 3))
                np.testing.assert_allclose(ints(a, name).minimum(0.5).numpy(), np.minimum(a, 0.5))

    def test_lowest_value(self):
        for name in INTS[::2]:
            lo = np.iinfo(name).min
            np.testing.assert_array_equal(ints([lo, 4, lo], name).minimum(ints([4, lo, lo], name)).numpy(), [lo, lo, lo])

    def test_sort(self):
        v = np.array([[3, 0, 7, 0, 2, 5], [1, 9, 9, 0, 4, 1]])
        for name in INTS:
            with self.subTest(dtype=name):
                x = ints(v, name)
                np.testing.assert_array_equal(x.sort()[0].numpy(), np.sort(v))
                np.testing.assert_array_equal(x.argsort().numpy(), np.argsort(v, kind="stable"))
                np.testing.assert_array_equal(x.topk(3)[0].numpy(), -np.sort(-v)[:, :3])


class TestNumbersPastTheDtype(unittest.TestCase):
    """A Python int the tensor's dtype cannot hold is not wrapped first: 256 beside uint8 was 0."""

    def test_compare(self):
        for name in INTS[:6]:
            lo, hi = int(np.iinfo(name).min), int(np.iinfo(name).max)
            x = ints([lo, 1, hi], name)
            for v, below in ((hi + 1, True), (hi + 45, True), (lo - 1, False), (lo - 200, False)):
                with self.subTest(dtype=name, v=v):
                    for out, want in ((x < v, below), (x <= v, below), (x > v, not below), (x >= v, not below), (v > x, below),
                                      (x == v, False), (x != v, True)):
                        np.testing.assert_array_equal(out.numpy(), [want] * 3)

    def test_bounds(self):
        for name in INTS[:6]:
            lo, hi = int(np.iinfo(name).min), int(np.iinfo(name).max)
            v = np.array([lo, 1, hi], name)
            x = ints(v, name)
            for out in (x.clip(lo - 1, hi + 1), x.maximum(lo - 1), x.minimum(hi + 1), x.clip(min_=lo - 9)):
                self.assertEqual(out.dtype, x.dtype)
                np.testing.assert_array_equal(out.numpy(), v)
        np.testing.assert_array_equal(ints([0, 1, 200], "uint8").hardtanh().numpy(), [0, 1, 1])

    def test_divide(self):
        u, v = ints([0, 7, 200, 255], "uint8"), np.array([0, 7, 200, 255])
        for d in (256, 300, 1000):
            np.testing.assert_allclose((u / d).numpy(), v / d, rtol=1e-6)
            np.testing.assert_array_equal((u // d).numpy(), v // d)
            np.testing.assert_array_equal((u % d).numpy(), v % d)
            np.testing.assert_array_equal(u.fmod(d).numpy(), np.fmod(v, d))
        np.testing.assert_allclose((300 / ints([1, 7, 200], "uint8")).numpy(), 300 / np.array([1, 7, 200]), rtol=1e-6)
        np.testing.assert_array_equal((300 // ints([2, 7, 200], "uint8")).numpy(), [150, 42, 1])
        np.testing.assert_array_equal((ints([-5, 5], "int8") // 200).numpy(), [-1, 0])
        self.assertEqual((ints([3], "uint8") ** 257).item(), pow(3, 257, 256))

    def test_wrapping_ops_still_wrap(self):
        u = ints([0, 7, 200], "uint8")
        np.testing.assert_array_equal((u + 300).numpy(), np.array([300, 307, 500]) % 256)
        np.testing.assert_array_equal((u * 300).numpy(), np.array([0, 2100, 60000]) % 256)


class TestWiderSums(unittest.TestCase):
    def test_convolution(self):
        """An int8 convolution sums in int32, a uint8 one in uint32 and a bool one counts."""
        rng = np.random.default_rng(0)
        x, w = rng.integers(0, 100, (2, 2, 6, 6)), rng.integers(0, 100, (4, 2, 3, 3))
        want = sum(x[:, None, :, i:i + 4, j:j + 4] * w[None, :, :, i, j, None, None] for i in range(3) for j in range(3)).sum(2)
        for name in INTS[:6]:
            out = ints(x, name).conv2d(ints(w, name))
            with self.subTest(dtype=name):
                self.assertEqual(out.dtype, dtypes.uint32 if name in UINTS else dtypes.int32)
                np.testing.assert_array_equal(out.numpy(), want)
        ones = Tensor(np.ones((1, 1, 4, 4), bool)).realize()
        self.assertEqual(ones.conv2d(ones).numpy().item(), 16)

    def test_scatter_add(self):
        idx = Tensor(np.zeros((1, 400), np.int32))
        for name in INTS[:6]:
            out = ints([[1, 2]], name).scatter_reduce(1, idx, ints(np.full((1, 400), 100), name), "sum")
            self.assertEqual(out.dtype, dtypes.uint32 if name in UINTS else dtypes.int32)
            np.testing.assert_array_equal(out.numpy(), [[40001, 2]])
        for dt in HALVES:
            # One at a time in bf16, 1 + 1 + ... stops at 256.
            out = Tensor([[1.0, 2.0]]).cast(dt).scatter_reduce(1, idx, Tensor.ones(1, 400).cast(dt).contiguous(), "sum")
            self.assertEqual(out.dtype, dt)
            np.testing.assert_allclose(out.float().numpy(), [[401, 2]], rtol=4e-3)

    def test_scatter_mean_and_max(self):
        idx, src = Tensor(np.array([[0, 0, 2]], np.int32)), np.array([[1, 2, 3]])
        for name, dt in (("float64", dtypes.float64), ("int64", dtypes.float32)):
            out = ints([[4, 5, 6]], name).scatter_reduce(1, idx, ints(src, name), "mean")
            self.assertEqual(out.dtype, dt)
            np.testing.assert_allclose(out.numpy(), [[7 / 3, 5, 4.5]], rtol=1e-7 if name == "int64" else 1e-15)
        for name in INTS:
            np.testing.assert_array_equal(ints([[0, 5, 6]], name).scatter_reduce(1, idx, ints(src, name), "amax").numpy(), [[2, 5, 6]])

    def test_half_layernorm(self):
        """The squares of 512 numbers near 300 sum past fp16's largest value; their mean does not."""
        x = np.random.default_rng(0).normal(300, 15, (4, 512)).astype(np.float32)
        for dt in HALVES:
            h = Tensor(x).cast(dt).contiguous().realize()
            r = h.float().numpy().astype(np.float64)
            want = (r - r.mean(-1, keepdims=True)) / np.sqrt(r.var(-1, keepdims=True) + 1e-5)
            np.testing.assert_allclose(h.layernorm().float().numpy(), want, atol=2e-2 if dt == dtypes.float16 else 0.15)
        np.testing.assert_allclose(ints(x.astype(np.int16), "int16").layernorm().numpy(),
                                   (lambda i: (i - i.mean(-1, keepdims=True)) / np.sqrt(i.var(-1, keepdims=True) + 1e-5))(np.trunc(x).astype(np.float64)), atol=1e-3)


class TestLosses(unittest.TestCase):
    def setUp(self):
        self.x = np.random.default_rng(0).normal(size=(5, 4)).astype(np.float32)
        self.y = np.array([1, -1, 3, -1, 0], np.int32)
        lp = self.x - np.log(np.exp(self.x.astype(np.float64)).sum(-1, keepdims=True))
        self.kept = self.y >= 0
        self.nll = -lp[np.arange(5), self.y] * self.kept
        self.grad = (np.exp(lp) - np.eye(4)[self.y]) * self.kept[:, None] / self.kept.sum()

    def test_labels_of_minus_one_are_ignored(self):
        x = Tensor(self.x).realize()
        for name in INTS[::2]:
            y = ints(self.y, name)
            self.assertAlmostEqual(x.sparse_categorical_crossentropy(y).item(), self.nll.sum() / 3, places=5)
        g, = x.sparse_categorical_crossentropy(Tensor(self.y)).gradient(x)
        np.testing.assert_allclose(g.numpy(), self.grad, atol=1e-6)
        np.testing.assert_allclose(x.sparse_categorical_crossentropy(Tensor(self.y), reduction="none").numpy(), self.nll, atol=1e-5)
        self.assertAlmostEqual(x.sparse_categorical_crossentropy(Tensor(self.y), reduction="sum").item(), self.nll.sum(), places=5)

    def test_every_label_kept(self):
        x, y = Tensor(self.x).realize(), np.array([1, 2, 3, 3, 0])
        lp = self.x - np.log(np.exp(self.x.astype(np.float64)).sum(-1, keepdims=True))
        for name in INTS:
            self.assertAlmostEqual(x.sparse_categorical_crossentropy(ints(y, name)).item(), -lp[np.arange(5), y].mean(), places=5)

    def test_minus_infinity_beside_the_label(self):
        x = self.x.copy()
        x[:, 2] = -np.inf
        y = np.array([1, 0, 3, 3, 0], np.int32)
        k = np.delete(x, 2, 1).astype(np.float64)
        lp = np.where(np.isfinite(x), x, 0) - np.log(np.exp(k).sum(-1, keepdims=True))
        self.assertAlmostEqual(Tensor(x).sparse_categorical_crossentropy(Tensor(y)).item(), -lp[np.arange(5), y].mean(), places=5)

    def test_half_logits_give_a_half_loss(self):
        y = Tensor(np.array([1, 2, 3, 3, 0], np.int32))
        for dt in HALVES:
            x = Tensor(self.x).cast(dt).contiguous().realize()
            for loss in (x.sparse_categorical_crossentropy(y), x.cross_entropy(y), x.cross_entropy(y, label_smoothing=0.1)):
                self.assertEqual(loss.dtype, dt)


class TestDtypes(unittest.TestCase):
    def test_inverse_functions_keep_a_half(self):
        v = np.array([-0.7, 0.0, 0.3], np.float32)
        for op, f in (("asin", np.arcsin), ("acos", np.arccos), ("atan", np.arctan), ("asinh", np.arcsinh)):
            for dt in (*HALVES, dtypes.float64):
                out = getattr(Tensor(v).cast(dt).contiguous(), op)()
                self.assertEqual(out.dtype, dt, op)
                np.testing.assert_allclose(host(out), f(v), atol=2e-2)

    def test_bool_cumprod(self):
        out = Tensor([True, True, False, True]).cumprod(0)
        self.assertEqual(out.dtype, dtypes.bool)
        np.testing.assert_array_equal(out.numpy(), [True, True, False, False])

    def test_f64_gradients(self):
        """The zero of the select a gradient builds was float32, so the f64 branch beside it read as 0."""
        a, b = np.array([-2.0, 0.5, 3.0]), np.array([1.0, -1.0, 2.0])
        for name, f, want in (("maximum", lambda x, y: x.maximum(y), a > b), ("minimum", lambda x, y: x.minimum(y), a < b),
                              ("clip", lambda x, y: x.clip(-1, 1), abs(a) < 1), ("leaky_relu", lambda x, y: x.leaky_relu(), np.where(a < 0, 0.01, 1)),
                              ("sort", lambda x, y: x.sort()[0], np.ones(3))):
            for dt in (dtypes.float64, dtypes.float32, *HALVES):
                with self.subTest(op=name, dtype=dt):
                    x, y = Tensor(a).cast(dt).contiguous().realize(), Tensor(b).cast(dt).contiguous().realize()
                    g, = f(x, y).sum().gradient(x)
                    self.assertEqual(g.dtype, dt)
                    np.testing.assert_allclose(host(g), want, rtol=1e-2)


if __name__ == "__main__":
    unittest.main()
