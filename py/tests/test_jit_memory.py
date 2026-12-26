"""A captured call's temporaries share one arena on the CPU (src/jit/plan.c), as tinygrad's jit_lower
plans the memory of the whole call (engine/jit.py, schedule/memory.py): the capture holds what lives
at one time, not all it computes.  What a live Tensor reads keeps its own buffer, a kernel that writes
only part of its output finds zeros in the rest, and every replay equals the same function without a
TinyJit.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_jit_memory.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Context, Tensor, TinyJit, nn
from thvm.helpers import GlobalCounters

N = 1 << 16
RNG = np.random.default_rng(0)


def held_by_capture(f, *args):
    """The bytes that f's capture adds, after a first call that it runs without one."""
    f(*args)
    before = GlobalCounters.mem_used
    f(*args)
    return GlobalCounters.mem_used - before


class TestJitMemory(unittest.TestCase):
    def test_a_chain_holds_two_values(self):
        def chain(x):
            for i in range(12):
                x = (x * 0.5 + i).contiguous()
            return x.realize()
        f = TinyJit(chain)
        x = Tensor(RNG.standard_normal(N).astype(np.float32)).realize()
        self.assertLess(held_by_capture(f, x), 5 * 4 * N)
        self.assertEqual(len(f.captured._linear.src), 12)
        for _ in range(3):
            x = Tensor(RNG.standard_normal(N).astype(np.float32)).realize()
            np.testing.assert_array_equal(f(x).numpy(), chain(x).numpy())

    def test_realizes_of_one_call_share(self):
        # Each value roots a realize of its own, which alone cannot tell when the last reader has run.
        def steps(x):
            for i in range(12):
                x = (x * 0.5 + i).realize()
            return x
        f = TinyJit(steps)
        x = Tensor(RNG.standard_normal(N).astype(np.float32)).realize()
        self.assertLess(held_by_capture(f, x), 5 * 4 * N)
        for _ in range(3):
            x = Tensor(RNG.standard_normal(N).astype(np.float32)).realize()
            np.testing.assert_array_equal(f(x).numpy(), steps(x).numpy())

    def test_a_kept_tensor_keeps_its_values(self):
        kept = []

        def steps(x):
            kept.clear()
            for i in range(8):
                x = (x * 0.5 + i).realize()
                if i in (2, 5):
                    kept.append(x)
            kept.append(x + 1)
            return x
        f = TinyJit(steps)
        for _ in range(5):
            data = RNG.standard_normal(256).astype(np.float32)
            got, want = f(Tensor(data).realize()).numpy(), []
            v = data
            for i in range(8):
                v = v * np.float32(0.5) + np.float32(i)
                want.append(v)
            np.testing.assert_allclose(got, want[7], rtol=1e-6)
            np.testing.assert_allclose(kept[0].numpy(), want[2], rtol=1e-6)
            np.testing.assert_allclose(kept[1].numpy(), want[5], rtol=1e-6)

    def test_a_part_written_buffer_is_zero_elsewhere(self):
        def pads(x):
            for i in range(6):
                x = (x[2:-2] * 1.5 + i).pad((2, 2)).contiguous()
            return x.realize()

        def slices(x):
            for i in range(5):
                t = (x + i).contiguous()
                t[3:9] = x[0:6] * 2
                x = t.contiguous()
            return x.realize()

        def scatters(x):
            idx = Tensor([5, 1, 9, 1])
            for i in range(5):
                x = Tensor.zeros(64).scatter_reduce(0, idx, x[:4], "sum", include_self=False).contiguous() + x + i
            return x.realize()
        for fn in (pads, slices, scatters):
            with self.subTest(fn=fn.__name__):
                f = TinyJit(fn)
                for _ in range(5):
                    data = RNG.standard_normal(64).astype(np.float32)
                    got = f(Tensor(data).realize()).numpy()
                    np.testing.assert_allclose(got, fn(Tensor(data).realize()).numpy(), rtol=1e-6)

    def test_state_carried_between_calls(self):
        class Counter:
            def __init__(self):
                self.n = Tensor.zeros(N).contiguous().realize()

            def __call__(self, x):
                y = ((x * 2).contiguous() + 1).contiguous()
                self.n.assign(self.n + y).realize()
                return (self.n * 2).contiguous().realize()
        eager, jit = Counter(), Counter()
        f = TinyJit(jit.__call__)
        for i in range(5):
            x = Tensor(np.full(N, i, np.float32)).realize()
            np.testing.assert_array_equal(f(x).numpy(), eager(x).numpy())
        np.testing.assert_array_equal(jit.n.numpy(), eager.n.numpy())

    def test_two_captures_and_a_dropped_one(self):
        def f1(x):
            return ((x * 2).contiguous().exp().contiguous() + x).contiguous().sin().realize()

        def f2(x):
            return ((x + 3).contiguous().sqrt().contiguous() * x).contiguous().cos().realize()
        j1, j2 = TinyJit(f1), TinyJit(f2)
        for i in range(8):
            x = Tensor(RNG.random(N).astype(np.float32)).realize()
            np.testing.assert_array_equal(j1(x).numpy(), f1(x).numpy())
            np.testing.assert_array_equal(j2(x).numpy(), f2(x).numpy())
            if i == 4:
                j1.reset()

    def test_prune(self):
        w = Tensor(RNG.standard_normal(N).astype(np.float32)).realize()

        def f(x):
            once = ((w * 2).contiguous() + 1).contiguous()
            return (((x + once).contiguous() * 2).contiguous() + once).realize()
        j = TinyJit(f, prune=True)
        for _ in range(5):
            x = Tensor(RNG.standard_normal(N).astype(np.float32)).realize()
            np.testing.assert_array_equal(j(x).numpy(), f(x).numpy())

    def test_training_step(self):
        # Four layers' activations and gradients, none of which a Tensor reads after the step.
        def train(jit):
            Tensor.manual_seed(3)
            layers = [nn.Linear(256, 256) for _ in range(4)]
            opt = nn.optim.Adam(nn.state.get_parameters(layers), lr=1e-3)

            def step(x):
                opt.zero_grad()
                y = x
                for layer in layers:
                    y = layer(y).tanh()
                loss = ((y - x) ** 2).mean().backward()
                return loss.realize(*opt.schedule_step())
            f = TinyJit(step) if jit else step
            rng, losses = np.random.default_rng(5), []
            for _ in range(6):
                losses.append(f(Tensor(rng.standard_normal((512, 256)).astype(np.float32)).realize()).item())
            return losses, [p.numpy() for p in nn.state.get_parameters(layers)]
        with Context(TRAINING=1):
            (want, want_p), (got, got_p) = train(False), train(True)
        np.testing.assert_allclose(got, want, rtol=1e-5)
        for a, b in zip(got_p, want_p):
            np.testing.assert_allclose(a, b, rtol=1e-4, atol=1e-6)


if __name__ == "__main__":
    unittest.main()
