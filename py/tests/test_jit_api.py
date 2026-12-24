"""TinyJit as tinygrad's class (engine/jit.py:39-183): `captured._linear.src` holds the ops a replay
runs, reset() captures afresh, a method jits through __get__, a call whose inputs alias, mismatch the
capture's shape, dtype or view, return a non-Tensor or capture nothing raises JitError, a TinyJit
capturing inside another raises RuntimeError, every op the capture ran replays (a kernel no result
reads too) but CAPTURING=0 keeps a realize out of the capture, and prune=True runs the ops that read
no input once.  A view of a realized buffer is an input as it stands: the capture reads its base
through the view, and a later call's other view raises JitError.  A pruned op's output is read through a copy, as a
later intermediate may take its arena slot.  A jit returning one of its inputs returns, on a replay,
that call's tensor, where it returned the capture call's stale one.  Only the inputs not in a buffer
yet are realized.  Realizes of one captured call share what they compute, but not a value whose
parameters one of them has written since.  Reading a value while capturing raises JitError, as every
replay would use it, and a capture that raises frees its slot.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_jit_api.py -q
"""
import itertools
import os
import unittest
from unittest import mock

import numpy as np

import helpers  # noqa: F401
from thvm import Context, Tensor, TinyJit, dtypes, nn, tensor
from thvm._misc import capturing
from thvm.engine.jit import JitError


def ops(f):
    return len(f.captured._linear.src) if f.captured is not None else 0


class TestJitApi(unittest.TestCase):
    def test_captured_reset_and_method(self):
        @TinyJit
        def add(a, b):
            return a + b

        for n in (10, 20):
            for _ in range(4):
                a, b = Tensor.randn(n, n), Tensor.randn(n, n)
                np.testing.assert_allclose(add(a, b).numpy(), a.numpy() + b.numpy(), atol=1e-6)
            self.assertEqual(ops(add), 1)
            add.reset()
            self.assertIsNone(add.captured)

        class Fun:
            def __init__(self):
                self.a = Tensor.randn(4).realize()

            @TinyJit
            def __call__(self, b):
                return (self.a + b).realize()

        fun = Fun()
        for _ in range(4):
            b = Tensor.randn(4)
            np.testing.assert_allclose(fun(b).numpy(), fun.a.numpy() + b.numpy(), atol=1e-6)
        self.assertEqual(ops(fun.__call__.func.__self__), 1)

    def test_jit_errors(self):
        @TinyJit
        def add(a, b):
            return (a + b).realize()

        a = Tensor.randn(3, 3)
        with self.assertRaises(JitError):
            add(a, a)
        for _ in range(3):
            add(Tensor.randn(3, 3), Tensor.randn(3, 3))
        with self.assertRaises(JitError):
            add(Tensor.randn(3, 3), Tensor.randn(4, 4))
        with self.assertRaises(JitError):
            add(Tensor.randn(3, 3), Tensor.randn(3, 3).cast(dtypes.int32))
        with self.assertRaises(JitError):
            add(a=Tensor.randn(3, 3), b=Tensor.randn(3, 3))

        @TinyJit
        def nothing(a):
            return None

        with self.assertRaises(JitError):
            for _ in range(3):
                nothing(Tensor.randn(2))

        @TinyJit
        def pair(a, i):
            return (a + 1).realize(), i

        with self.assertRaises(JitError):
            for i in range(3):
                pair(Tensor.randn(2), i)

    def test_returns_its_input(self):
        @TinyJit
        def f(a, b):
            return b.assign(a + 1)

        for i in range(5):
            b = Tensor.empty(1)
            c = f(Tensor([float(i)]), b)
            self.assertIs(c, b)
            self.assertEqual(c.item(), i + 1)

    def test_view_input_mismatch(self):
        @TinyJit
        def inc(a):
            return (a + 1).realize()

        # A real buffer: an arange has none, and each slice of it would get its own.
        base = Tensor(np.arange(20, dtype=np.float32).reshape(4, 5)).realize()
        with self.assertRaises(JitError):
            for i in range(4):
                np.testing.assert_array_equal(inc(base[:, i:i + 2]).numpy(), base.numpy()[:, i:i + 2] + 1)

    def test_view_input_replays_on_its_base(self):
        @TinyJit
        def inc(a):
            return (a + 1).realize()

        for i in range(5):
            base = Tensor(np.arange(20, dtype=np.float32).reshape(4, 5) * (i + 1)).realize()
            np.testing.assert_array_equal(inc(base[:, 1:3]).numpy(), base.numpy()[:, 1:3] + 1)
        self.assertEqual(ops(inc), 1)

    def test_reading_a_value_while_capturing(self):
        # A replay would scale by the captured call's sum (tinygrad tensor.py:276-280).
        def scaled(a):
            return (a * a.sum().item()).realize()

        def args(i):
            return Tensor(np.array([1.0, i], np.float32)).realize()

        f = TinyJit(scaled)
        np.testing.assert_array_equal(f(args(1)).numpy(), [2, 2])
        for _ in range(2):
            with self.assertRaisesRegex(JitError, "baked in"):
                f(args(2))
        with mock.patch.dict(os.environ, {"UNSAFE_ALLOW_JIT_BUFFER": "1"}):
            np.testing.assert_array_equal(f(args(2)).numpy(), [3, 6])
        np.testing.assert_array_equal(f(args(3)).numpy(), [3, 9])

    def test_a_failed_capture_frees_its_slot(self):
        # The second call captures; 63 captures can be live.
        def fails_when_capturing(a):
            b = (a + 1).realize()
            if capturing:
                raise ValueError("no")
            return b

        x = Tensor([1.0, 2.0]).realize()
        for _ in range(70):
            f = TinyJit(fails_when_capturing)
            f(x)
            with self.assertRaisesRegex(ValueError, "no"):
                f(x)

        g = TinyJit(lambda a: (a * 2).realize())
        for i in range(3):
            np.testing.assert_array_equal(g(Tensor([1.0, i]).realize()).numpy(), [2, 2 * i])
        self.assertIsNotNone(g.captured)

    def test_realizes_only_lazy_inputs(self):
        # A pass over inputs already in buffers cost every replay of two or more 0.17 ms.
        @TinyJit
        def f(a, b, c):
            return (a + b * c).realize()

        def args(i):
            return Tensor([i, 1.0]).realize(), Tensor([[2.0, i], [3.0, 4.0]]).realize()[0], Tensor([5.0, i]).realize()

        for i in range(4):
            a, b, c = args(float(i))
            with mock.patch("thvm.tensor._realize_now", wraps=tensor._realize_now) as realize:
                got = f(a, b, c)
            if i > 1:
                realize.assert_not_called()
            np.testing.assert_array_equal(got.numpy(), [i + 10, 1 + i * i])
        a, b, c = args(7.0)
        with mock.patch("thvm.tensor._realize_now", wraps=tensor._realize_now) as realize:
            got = f(a * 2, b, c)
        self.assertEqual(realize.call_count, 1)
        self.assertEqual(len(realize.call_args.args), 1)
        np.testing.assert_array_equal(got.numpy(), [24, 51])

    def test_loss_realized_after_the_step(self):
        # It reads the parameters the step wrote, as without a TinyJit and in tinygrad; realized
        # before the step, the old ones.  The squared error shares x @ w with its gradient.
        losses = {"squared": lambda w, x, y: ((x @ w - y) ** 2).mean(), "linear": lambda w, x, y: (x @ w * y).mean()}
        rng = np.random.default_rng(3)
        w0 = rng.standard_normal((6, 4)).astype(np.float32)
        batches = [(rng.standard_normal((8, 6)).astype(np.float32), rng.standard_normal((8, 4)).astype(np.float32))
                   for _ in range(5)]
        for name, loss_of in losses.items():
            for opt_name, jit, after in itertools.product(("SGD", "Adam"), (False, True), (False, True)):
                with self.subTest(loss=name, opt=opt_name, jit=jit, after=after), Context(TRAINING=1):
                    w = Tensor(w0.copy())
                    opt = getattr(nn.optim, opt_name)([w], lr=0.1)

                    def step(x, y):
                        loss = loss_of(w, x, y)
                        opt.zero_grad()
                        loss.backward()
                        if not after:
                            loss.realize()
                        opt.step()
                        return loss.realize()
                    f = TinyJit(step) if jit else step
                    for x, y in batches:
                        old = w.numpy().copy()
                        got = f(Tensor(x).realize(), Tensor(y).realize()).numpy()
                        want = loss_of(w.numpy() if after else old, x, y)
                        np.testing.assert_allclose(got, want, rtol=1e-5, atol=1e-6)

    def test_two_steps_in_one_call(self):
        def train(f, w, xs):
            return [f(Tensor(x).realize()).numpy() for x in xs], w.numpy()
        xs = np.random.default_rng(4).standard_normal((5, 8, 3)).astype(np.float32)
        got = []
        for jit in (False, True):
            with Context(TRAINING=1):
                w = Tensor(np.ones((3, 2), np.float32))
                opt = nn.optim.SGD([w], lr=0.05)

                def step(x):
                    out = []
                    for _ in range(2):
                        loss = ((x @ w).tanh() ** 2).sum()
                        opt.zero_grad()
                        loss.backward()
                        out.append(loss.realize())
                        opt.step()
                    return out[0].stack(out[1]).realize()
                got.append(train(TinyJit(step) if jit else step, w, xs))
        np.testing.assert_allclose(got[1][0], got[0][0], rtol=1e-6)
        np.testing.assert_allclose(got[1][1], got[0][1], rtol=1e-6)

    def test_jit_inside_jit(self):
        @TinyJit
        def f(t):
            return t + 1

        @TinyJit
        def g(t):
            return f(t) * 3

        self.assertEqual(g(Tensor([1])).realize().item(), 6)
        with self.assertRaisesRegex(RuntimeError, "having TinyJit inside another TinyJit"):
            g(Tensor([2])).realize()

    def test_not_capturing(self):
        @TinyJit
        def add_dead(a, b):
            Tensor.zeros(4, 4).contiguous().realize()
            return (a + b).realize()

        for i in range(4):
            np.testing.assert_array_equal(add_dead(Tensor([i]), Tensor([i])).numpy(), [2 * i])
        self.assertEqual(ops(add_dead), 2)

        @TinyJit
        def add(a, b):
            with Context(CAPTURING=0):
                (Tensor.arange(4) * 2).realize()
            return (a + b).realize()

        for i in range(4):
            np.testing.assert_array_equal(add(Tensor([i]), Tensor([i])).numpy(), [2 * i])
        self.assertEqual(ops(add), 1)

    def test_prune(self):
        w = Tensor.rand(16).realize()

        def f(x):
            return ((w * 2).realize() + x).realize()

        plain, pruned = TinyJit(f), TinyJit(f, prune=True)
        for jf, n in ((plain, 2), (pruned, 1)):
            for _ in range(4):
                x = Tensor.rand(16).realize()
                np.testing.assert_allclose(jf(x).numpy(), w.numpy() * 2 + x.numpy(), rtol=1e-6)
            self.assertEqual(ops(jf), n)

    def test_prune_once_output_outlives_its_arena_slot(self):
        # s1 reads no input; s3's slot may reuse s1's once s2 has read it.
        w = Tensor.rand(16).realize()

        @TinyJit(prune=True)
        def f(x):
            return x + (x * (x + (w * 2).sum()).sum()).sum()

        def ref(x):
            s1 = (w.numpy() * 2).sum()
            return x + (x * (x + s1).sum()).sum()

        for _ in range(5):
            x = Tensor.rand(16).realize()
            np.testing.assert_allclose(f(x).numpy(), ref(x.numpy()), rtol=1e-5)


if __name__ == "__main__":
    unittest.main()
