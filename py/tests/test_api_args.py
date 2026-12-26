"""The arguments of thvm's Tensor methods, layers and optimizers are tinygrad's, with its defaults,
and one that is not is refused, not dropped.

    make py && DEV=cpu PYTHONPATH=py:../tinygrad python -m pytest py/tests/test_api_args.py -q
"""
import hashlib
import http.server
import inspect
import pathlib
import tempfile
import threading
import unittest

import numpy as np

import helpers  # noqa: F401
import thvm
import tinygrad
import tinygrad.nn
import tinygrad.nn.optim
from thvm import Tensor, dtypes
from thvm.helpers import fetch

# Methods whose first argument thvm names otherwise, or takes as varargs.
RENAMED = {"pad", "permute", "reshape", "shrink", "shrink_to", "const_like"}
# thvm's None stands for int32 here, an optimizer in one buffer has the same values, and Tensor()
# is thvm's alone.
DEFAULTS = {("randint", "dtype"), ("randperm", "dtype"), ("SGD", "fused"), ("Adam", "fused"), ("AdamW", "fused"),
            ("LAMB", "fused"), ("LARS", "fused"), ("Muon", "fused"), ("__init__", "data")}
# The axis to shard over: thvm has one device.
ABSENT = {("full", "axis"), ("empty", "axis")}


def differences(name, ours, theirs):
    a, b = (inspect.signature(f).parameters for f in (ours, theirs))
    open_ = any(p.kind is p.VAR_KEYWORD for p in a.values())
    for k, p in b.items():
        if k == "self" or p.kind in (p.VAR_POSITIONAL, p.VAR_KEYWORD):
            continue
        if k not in a:
            if not open_ and (name, k) not in ABSENT:
                yield f"{name} lacks {k}"
        elif (name, k) not in DEFAULTS and a[k].default != p.default and repr(a[k].default) != repr(p.default):
            yield f"{name}: {k} is {a[k].default!r}, not {p.default!r}"
    ours, theirs = [k for k in a if k in b], [k for k in b if k in a]
    if ours != theirs and name != "__init__":      # Tensor(data, dtype, device) is thvm's own order
        yield f"{name} takes {ours}, not {theirs}"


class TestSignatures(unittest.TestCase):
    def _check(self, ours, theirs, names):
        out = []
        for n in names:
            f, g = getattr(ours, n, None), getattr(theirs, n)
            if callable(f) and callable(g):
                out += differences(n, f, g)
        self.assertEqual(out, [])

    def test_tensor(self):
        self._check(Tensor, tinygrad.Tensor,
                    [n for n in dir(tinygrad.Tensor) if not n.startswith("_") and n not in RENAMED] + ["__init__"])

    def test_layers(self):
        self._check(thvm.nn, tinygrad.nn, [n for n, c in vars(tinygrad.nn).items()
                                           if inspect.isclass(c) and c.__module__ == "tinygrad.nn"])

    def test_optimizers(self):
        self._check(thvm.nn.optim, tinygrad.nn.optim, ["SGD", "Adam", "AdamW", "LAMB", "LARS", "Muon", "OptimizerGroup"])

    def test_unknown_keyword_raises(self):
        t = Tensor([1.0, 2.0])
        for f in (lambda **k: Tensor.zeros(2, **k), lambda **k: Tensor.ones(2, **k), lambda **k: Tensor.full((2,), 1, **k),
                  lambda **k: Tensor.empty(2, **k), lambda **k: Tensor.eye(2, **k), lambda **k: Tensor.rand(2, **k),
                  lambda **k: Tensor.randn(2, **k), lambda **k: Tensor.normal(2, **k), lambda **k: Tensor.uniform(2, **k),
                  lambda **k: Tensor.randint(2, **k), lambda **k: Tensor.randperm(2, **k), lambda **k: t.zeros_like(**k),
                  lambda **k: t.full_like(1, **k), lambda **k: t.rand_like(**k), lambda **k: t.realize(**k),
                  lambda **k: thvm.nn.optim.SGD([t], **k), lambda **k: thvm.nn.optim.AdamW([t], **k),
                  lambda **k: thvm.nn.optim.Muon([t], **k)):
            f()
            with self.assertRaises(TypeError):
                f(dtpye="float32")


class TestTruth(unittest.TestCase):
    def test_a_tensor_has_no_truth_value(self):
        x, y = Tensor([1, 2]), Tensor([3, 4])
        for f in (lambda: bool(x), lambda: bool(x == y), lambda: bool(Tensor(1)), lambda: x in [y, x], lambda: [y, x].index(x)):
            with self.assertRaises(TypeError):
                f()
        self.assertTrue((x == Tensor([1, 2])).all().item())
        with self.assertRaises(TypeError):
            del x[0]


class TestArguments(unittest.TestCase):
    def check(self, t, dtype, want, tol=0.0):
        self.assertEqual(t.dtype, dtype)
        np.testing.assert_allclose(t.numpy(), want, rtol=tol, atol=tol)

    def test_softmax_dtype(self):
        v = np.array([[1.0, 2.5, -3.0], [9.0, 0.25, 8.0]])
        e = np.exp(v - v.max(1, keepdims=True))
        p = e / e.sum(1, keepdims=True)
        for src, dt, tol in (("float16", "float32", 1e-6), ("float32", "float64", 1e-14), ("float32", "float16", 2e-3)):
            t = Tensor(v, dtype=src)
            self.check(t.softmax(dtype=dt), getattr(dtypes, dt), p, tol)
            self.check(t.log_softmax(1, dt), getattr(dtypes, dt), np.log(p), 5 * tol)
            self.check((-t).softmin(dtype=dt), getattr(dtypes, dt), p, tol)
        i = np.array([[1, 2, 3]])
        self.check(Tensor(i).softmax(dtype="float64"), dtypes.float64, np.exp(i - 3.0) / np.exp(i - 3.0).sum(), 1e-14)

    def test_conv2d_dtype(self):
        """300 * 300 is past the largest fp16; a sum in float64 keeps the bits float32 drops."""
        x, w = Tensor.full((1, 2, 3, 3), 300.0, dtype="float16").contiguous(), Tensor.full((2, 1, 2, 2), 300.0, dtype="float16").contiguous()
        self.assertTrue(np.isinf(x.conv2d(w, groups=2).numpy()).all())
        self.check(x.conv2d(w, groups=2, dtype="float32"), dtypes.float32, np.full((1, 2, 2, 2), 360000.0))
        w1 = Tensor.full((1, 2, 2, 2), 300.0, dtype="float16").contiguous()
        self.check(x.conv2d(w1, Tensor([1.0]), dtype="float32"), dtypes.float32, np.full((1, 1, 2, 2), 720001.0))
        r = np.random.default_rng(0)
        a, k = r.random((1, 1, 4, 4), np.float32), r.random((1, 1, 4, 4), np.float32)
        self.check(Tensor(a).conv2d(Tensor(k), dtype="float64"), dtypes.float64,
                   (a.astype(np.float64) * k).sum().reshape(1, 1, 1, 1), 1e-14)

    def test_linear_dtype(self):
        x, w, b = (Tensor(v, dtype="float16") for v in ([[300.0, 300.0]], [[300.0], [300.0]], [1.0]))
        self.check(x.linear(w, b, dtype="float32"), dtypes.float32, [[180001.0]])
        self.check(x.linear(Tensor([300.0, 2.0], dtype="float16"), dtype="float32"), dtypes.float32, [[90000.0, 600.0]])

    def test_reverse(self):
        a, b = np.arange(6.0).reshape(2, 3), np.arange(6.0, 12.0).reshape(3, 2)
        ta, tb = Tensor(a, dtype="float32"), Tensor(b, dtype="float32")
        for got, want in ((ta.matmul(tb, True), b @ a), (ta.matmul(tb), a @ b), (ta.__rmatmul__(tb), b @ a),
                          (ta.add(1, True), a + 1), (ta.mul(3, True), a * 3), (ta.maximum(x=2), np.maximum(a, 2))):
            np.testing.assert_array_equal(got.numpy(), want)
        half = Tensor([[300.0]], dtype="float16")
        self.check(half.matmul(half, True, "float32"), dtypes.float32, [[90000.0]])

    def test_tensor_of_a_tensor(self):
        self.check(Tensor(Tensor([1.5, 2.5]), dtype="int32"), dtypes.int32, [1, 2])

    def test_argmax_counts_past_2_to_the_24(self):
        v = np.zeros(2**24 + 11, np.uint8)
        v[7] = 1
        t = Tensor(v)
        self.assertEqual(t.argmax().item(), 7)
        self.assertEqual((1 - t).argmin().item(), 7)


class TestMethods(unittest.TestCase):
    def test_rearrange(self):
        v = np.arange(24).reshape(2, 3, 4)
        t = Tensor(v)
        for f, sizes, want in (("a b c -> c a b", {}, v.transpose(2, 0, 1)), ("a b c -> a (b c)", {}, v.reshape(2, 12)),
                               ("a b (c d) -> (d a) c b", {"d": 2}, v.reshape(2, 3, 2, 2).transpose(3, 0, 2, 1).reshape(4, 2, 3)),
                               ("... c -> c ...", {}, v.transpose(2, 0, 1)), ("a ... -> a (...)", {}, v.reshape(2, 12)),
                               ("a b c -> a 1 b c", {}, v.reshape(2, 1, 3, 4)), ("a b c -> b (a c)", {"c": 4}, v.transpose(1, 0, 2).reshape(3, 8))):
            with self.subTest(f):
                np.testing.assert_array_equal(t.rearrange(f, **sizes).numpy(), want)
                np.testing.assert_array_equal(tinygrad.Tensor(v).rearrange(f, **sizes).numpy(), want)
        for f, sizes in (("a b c -> a b", {}), ("a b c -> a (b c", {}), ("a b c", {}), ("a b c -> a b c", {"d": 2}), ("a b c -> a b c", {"c": 3})):
            with self.subTest(f), self.assertRaises(AssertionError):
                t.rearrange(f, **sizes)

    def test_data_and_nbytes(self):
        for dt in ("bool", "int8", "uint16", "int64", "float16", "float32", "float64"):
            v = np.array([[1, 0, 1], [0, 1, 1]])
            t = Tensor(v, dtype=dt)
            d = t.data()
            self.assertEqual((d.shape, d.format, d.nbytes), ((2, 3), t.dtype.fmt, t.nbytes()))
            np.testing.assert_array_equal(np.asarray(d), v)
        self.assertEqual(Tensor(7).data().tolist(), 7)
        self.assertEqual(Tensor.empty(0, 2).data().nbytes, 0)
        self.assertEqual(Tensor([1.0], dtype="bfloat16").nbytes(), 2)
        with self.assertRaises(AssertionError):
            Tensor([1.0], dtype="bfloat16").data()

    def test_many_operands(self):
        a, b, c = Tensor([1, 2]), Tensor([3, 5]), Tensor([7, 6])
        self.assertEqual([a.usum(b, c).tolist(), a.uprod([b, c]).tolist(), c.uand(b).tolist(), a.usum().tolist()],
                         [[11, 13], [21, 60], [3, 4], [1, 2]])


class TestOptimizers(unittest.TestCase):
    def test_sgd_classic_keeps_each_gradients_learning_rate(self):
        """b = 0.9 b + lr g, against the popular b = 0.9 b + g with lr on the update."""
        for classic in (False, True):
            for nesterov in (False, True):
                p, b = np.array([1.0, -2.0]), np.zeros(2)
                t = Tensor(p, dtype="float32")
                opt = thvm.nn.optim.SGD([t], lr=0.1, momentum=0.9, nesterov=nesterov, classic=classic)
                with thvm.Context(TRAINING=1):
                    for lr in (0.1, 0.05, 0.4):
                        opt.lr = lr
                        opt.zero_grad()
                        (t.square().sum()).backward()
                        opt.step()
                        g = 2 * p * (lr if classic else 1)
                        b = 0.9 * b + g
                        p = p - ((g + 0.9 * b) if nesterov else b) * (1 if classic else lr)
                np.testing.assert_allclose(t.numpy(), p, rtol=1e-5)

    def test_group(self):
        a, b = Tensor([1.0]), Tensor([1.0])
        opt = thvm.nn.optim.OptimizerGroup(thvm.nn.optim.SGD([a], lr=0.5), thvm.nn.optim.SGD([b], lr=0.25))
        with thvm.Context(TRAINING=1):
            (a + 2 * b).sum().backward()
            opt.step()
        self.assertEqual((a.item(), b.item(), opt[1].lr), (0.5, 0.5, 0.25))
        opt.zero_grad()
        self.assertTrue(a.grad is None and b.grad is None)


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = self.headers.get("X-Test", "none").encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(body) + (5 if self.path == "/short" else 0)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args): pass


class TestFetch(unittest.TestCase):
    def test_headers_size_and_sha256(self):
        srv = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        url = f"http://127.0.0.1:{srv.server_port}"
        with tempfile.TemporaryDirectory() as d:
            d = pathlib.Path(d)
            sha = hashlib.sha256(b"yes").hexdigest()
            self.assertEqual(fetch(url, d / "a", headers={"X-Test": "yes"}, sha256=sha).read_bytes(), b"yes")
            with self.assertRaises(RuntimeError):
                fetch(url, d / "b", sha256=sha)
            with self.assertRaises(RuntimeError):
                fetch(url + "/short", d / "c")
            self.assertFalse((d / "b").exists() or (d / "c").exists())
            self.assertEqual(fetch(str(d / "a")), d / "a")
        srv.shutdown()


if __name__ == "__main__":
    unittest.main()
