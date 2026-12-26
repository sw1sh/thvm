"""jit_save and jit_load, after tinygrad's test/runtime/test_jit_save.py (3f62a5df): a captured function
as a .safetensors file, and back, in this process or in a fresh one, which then builds no graph.  The
file holds the buffers the capture reads and no kernel makes, so a function with state (an assign, a
random draw, an optimizer step) goes on from the state it was saved in; `refs` keeps named Tensors out.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_jit_save.py -q
"""
import json
import os
import tempfile
import unittest

import numpy as np

from helpers import run_child
from thvm import Context, Tensor, TinyJit, dtypes, nn
from thvm.engine.jit import JitError, jit_load, jit_save
from thvm.nn.state import safe_load, safe_load_metadata, safe_save


def rnd(*shape, seed=0):
    return np.random.default_rng(seed).standard_normal(shape).astype(np.float32)


class Net:
    def __init__(self):
        self.c = nn.Conv2d(3, 8, 3, padding=1)
        self.b = nn.BatchNorm(8)
        self.l = nn.Linear(8, 5)

    def __call__(self, x):
        return self.l(self.b(self.c(x)).relu().mean((2, 3))).softmax(-1)


def attention(q, k):
    """Matmuls, a softmax and a causal mask: kernels that BLAS runs and kernels that C runs."""
    w = (q @ k.transpose(-2, -1)) * 0.25
    mask = Tensor.ones(w.shape[-2], w.shape[-1]).tril()
    return mask.where(w, -float("inf")).softmax(-1) @ k


class TestJitSave(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.fn, self.fn2 = [os.path.join(self.dir.name, n) for n in ("a.safetensors", "b.safetensors")]

    def tearDown(self):
        self.dir.cleanup()

    def captured(self, f, *args, prune=False):
        j = TinyJit(f, prune=prune)
        for _ in range(3):
            j(*args)
        return j

    def same(self, f, *shapes, prune=False):
        """A loaded f computes f's bits on new inputs, as often as it is called."""
        jit = self.captured(f, *[Tensor(rnd(*s, seed=9)).realize() for s in shapes], prune=prune)
        jit_save(jit, self.fn)
        loaded = jit_load(self.fn)
        for seed in (1, 2, 1):
            xs = [Tensor(rnd(*s, seed=seed + i)).realize() for i, s in enumerate(shapes)]
            want = jit(*xs).numpy().copy()
            np.testing.assert_array_equal(loaded(*xs).numpy(), want)
        return loaded

    def test_elementwise(self):
        w = Tensor(rnd(4, 6)).realize()
        self.same(lambda x: (x * w + 1).exp(), (4, 6))

    def test_net(self):
        for prune in (False, True):
            net = Net()
            self.same(lambda x: net(x), (2, 3, 8, 8), prune=prune)

    def test_attention(self):
        self.same(attention, (2, 7, 16), (2, 7, 16))

    def test_dtypes(self):
        half = Tensor(rnd(8, 8)).cast(dtypes.float16).realize()
        ints = Tensor(np.arange(-32, 32, dtype=np.int8).reshape(8, 8)).realize()
        self.same(lambda x: (x.cast(dtypes.float16) @ half).float() + ints.sum(0), (8, 8))

    def test_view_result(self):
        self.same(lambda x: (x * 2).contiguous().permute(1, 0)[1:, ::2].reshape(5, 2), (4, 6))

    def test_result_shapes(self):
        x, y = Tensor(rnd(3, 4)).realize(), Tensor(rnd(3, 4, seed=1)).realize()
        f = self.captured(lambda x, y: {"sum": x + y, "rest": [(x * y,), None, x]}, x, y)
        jit_save(f, self.fn, metadata={"name": "test"})
        self.assertEqual(safe_load_metadata(self.fn)[2]["__metadata__"]["name"], "test")
        a, b = Tensor(rnd(3, 4, seed=2)).realize(), Tensor(rnd(3, 4, seed=3)).realize()
        out = jit_load(self.fn)(a, b)
        np.testing.assert_array_equal(out["sum"].numpy(), a.numpy() + b.numpy())
        np.testing.assert_array_equal(out["rest"][0][0].numpy(), a.numpy() * b.numpy())
        self.assertIsNone(out["rest"][1])
        self.assertIs(out["rest"][2], a)

    def test_state(self):
        # The file has the count at the save; the loaded jit counts on by itself.
        n, x = Tensor([0.0]).contiguous().realize(), Tensor([10.0]).realize()
        f = self.captured(lambda x: x + n.assign(n + 1), x)
        self.assertEqual(n.item(), 3)
        jit_save(f, self.fn)
        loaded = jit_load(self.fn)
        self.assertEqual([loaded(x).item() for _ in range(3)], [14, 15, 16])
        self.assertEqual(n.item(), 3)
        jit_save(loaded, self.fn2)
        self.assertEqual((jit_load(self.fn2)(x).item(), loaded(x).item(), f(x).item()), (17, 17, 14))
        self.assertEqual(jit_load(self.fn)(x).item(), 14)

    def test_training_step(self):
        w = Tensor(rnd(6, 1)).realize()
        opt = nn.optim.Adam([w], lr=0.01)
        x, y = Tensor(rnd(16, 6, seed=1)).realize(), Tensor(rnd(16, 1, seed=2)).realize()

        def step(x, y):
            with Context(TRAINING=1):
                opt.zero_grad()
                loss = (x @ w - y).square().mean().backward()
                opt.step()
                return loss.realize()
        f = self.captured(step, x, y)
        jit_save(f, self.fn)
        loaded = jit_load(self.fn)
        want = [f(x, y).item() for _ in range(5)]
        (Tensor(rnd(64, 64)) @ Tensor(rnd(64, 64))).realize()
        self.assertEqual([loaded(x, y).item() for _ in range(5)], want)

    def test_in_place_kernels_outlive_other_realizes(self):
        # Only the capture knows a loaded kernel that writes the state, whatever is realized in between.
        w, x = Tensor(rnd(6, 6)).realize(), Tensor(rnd(6, 6, seed=1)).realize()
        f = self.captured(lambda x: w.assign(w * 0.5 + x).realize(), x)
        jit_save(f, self.fn)
        loaded, want = jit_load(self.fn), w.numpy().copy()
        for i in range(8):
            got = loaded(x)
            want = want * np.float32(0.5) + x.numpy()
            for k in range(3):
                (Tensor(rnd(9 + i, 9 + k)) + 1).sum(0).realize()
            np.testing.assert_allclose(got.numpy(), want, rtol=1e-6)

    def test_refs(self):
        net, x = Net(), Tensor(rnd(2, 3, 8, 8)).realize()
        f = self.captured(lambda x: net(x), x)
        jit_save(f, self.fn2)
        jit_save(f, self.fn, refs=net)
        self.assertLess(sum(k != "__metadata__" for k in safe_load_metadata(self.fn)[2]),
                        sum(k != "__metadata__" for k in safe_load_metadata(self.fn2)[2]))
        weights = os.path.join(self.dir.name, "w.safetensors")
        safe_save(nn.state.get_state_dict(net), weights)
        np.testing.assert_array_equal(jit_load(self.fn, refs=safe_load(weights))(x).numpy(), f(x).numpy())
        with self.assertRaises(KeyError):
            jit_load(self.fn)

    def test_refused(self):
        x = Tensor(rnd(4)).realize()
        with self.assertRaises(JitError):
            jit_save(TinyJit(lambda x: x + 1), self.fn)
        f = self.captured(lambda x, s: x * s, x, 3)
        jit_save(f, self.fn)
        loaded = jit_load(self.fn)
        np.testing.assert_array_equal(loaded(x, 3).numpy(), x.numpy() * 3)
        for bad in ((x, 4), (Tensor(rnd(5)).realize(), 3), (x.cast(dtypes.int32).realize(), 3)):
            with self.assertRaises(JitError):
                loaded(*bad)
        with open(self.fn, "rb") as fp:
            data = fp.read()
        with open(self.fn2, "wb") as fp:
            fp.write(data.replace(b";D 0 ", b";D 9 "))
        with self.assertRaises(JitError):
            jit_load(self.fn2)

    def test_fresh_process(self):
        net, x = Net(), rnd(2, 3, 8, 8, seed=4)
        f = self.captured(lambda x: net(x), Tensor(rnd(2, 3, 8, 8)).realize(), prune=True)
        jit_save(f, self.fn)
        np.save(self.fn2 + ".npy", x)
        r = run_child("import json, sys, numpy as np\n"
                      "from thvm import Tensor\n"
                      "from thvm.engine.jit import jit_load\n"
                      "f = jit_load(sys.argv[1])\n"
                      "x = Tensor(np.load(sys.argv[2])).realize()\n"
                      "print(json.dumps([f(x).numpy().tolist() for _ in range(2)]))", 120, self.fn, self.fn2 + ".npy")
        self.assertEqual(r.returncode, 0, r.stderr[-2000:])
        want = f(Tensor(x).realize()).numpy()
        for got in json.loads(r.stdout.strip().splitlines()[-1]):
            np.testing.assert_array_equal(np.array(got, dtype=np.float32), want)


if __name__ == "__main__":
    unittest.main()
