"""A realize's planned buffers: when one kernel's storage may go to another.

Every result is planned before any kernel runs, and kernels run in the order the graph needs them,
not by depth.  Two ways a planner gave away storage that was still needed, both on Metal, whose
planner recycles whole buffers:

- the buffers that two results share stayed on the free list when the kernels started, so a kernel
  found its own output buffer free and was handed another kernel's (the gradients of a linear
  layer, realized together, came out wrong in 8 of 15 orders);
- a buffer was free once its deepest reader was planned, though a shallow kernel can run later.
"""
import itertools
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor, TinyJit

BS, F, C = 2, 3, 4


def fresh(seed):
    rng = np.random.default_rng(seed)
    x, w, b = (rng.standard_normal(s).astype(np.float32) for s in ((BS, F), (F, C), (C,)))
    t = np.eye(C, dtype=np.float32)[rng.integers(0, C, BS)]
    e = np.exp(x @ w + b)
    d = (e / e.sum(1, keepdims=True) - t) / BS
    return (x, w, b, t), (d @ w.T, x.T @ d, d.sum(0))


def grads(order, x, w, b, t):
    loss = ((x @ w + b).log_softmax(axis=1) * t).sum(axis=1).mean() * -1.0
    g = loss.gradient(x, w, b)
    out = [g[i] for i in order]
    Tensor.realize(*out)
    return out


class TestPlannedBufferReuse(unittest.TestCase):
    def check(self, step, order, seed):
        data, want = fresh(seed)
        got = step(*[Tensor(v).realize() for v in data])
        for g, i in zip(got, order):
            np.testing.assert_allclose(g.numpy(), want[i], rtol=1e-4, atol=1e-6, err_msg=f"{order}, d{'xwb'[i]}")

    def orders(self):
        for n in (1, 2, 3):
            yield from itertools.permutations(range(3), n)

    def test_eager(self):
        for order in self.orders():
            with self.subTest(order=order):
                self.check(lambda *a: grads(order, *a), order, 0)

    def test_captured(self):
        for order in self.orders():
            with self.subTest(order=order):
                step = TinyJit(lambda *a: grads(order, *a))
                for seed in range(4):
                    self.check(step, order, seed)

    def test_shallow_reader_runs_last(self):
        n = 4
        rng = np.random.default_rng(3)
        x = rng.standard_normal((n, n)).astype(np.float32)

        def wide(t):
            return t.sum(axis=1, keepdim=True).expand(n, n) * 0.5

        def np_wide(v):
            return np.broadcast_to(v.sum(1, keepdims=True), (n, n)) * 0.5

        t = Tensor(x).realize()
        s, v = wide(wide(t)), np_wide(np_wide(x))
        # t * s is shallow and read last, after the deeper maximum
        got = ((s * t).max(axis=1, keepdim=True).expand(n, n) * (t * s)).sum(axis=1)
        want = (np.broadcast_to((v * x).max(1, keepdims=True), (n, n)) * (x * v)).sum(1)
        np.testing.assert_allclose(got.numpy(), want, rtol=1e-4)


if __name__ == "__main__":
    unittest.main()
