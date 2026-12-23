"""Random graphs of products, sums, matrix products, broadcast reductions and views, against numpy.

Each node reads recent nodes, so views and reductions are shared between readers that index them
differently.  A wider run found bugs the other scheduler tests had missed: a view of a fused reduction
read at another reader's index, a crash on the same graphs, a buffer recycled before its last reader,
and one reduction held twice by a kernel.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_random_graphs.py -q
    SEEDS=1000 widens the run
"""
import os
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor

N = 4
SEEDS = int(os.environ.get("SEEDS", "60"))


def wide(v, axis, f):
    return np.broadcast_to(f(v, axis, keepdims=True), (N, N))


OPS = [
    (lambda t, u: t * u, lambda v, w: v * w),
    (lambda t, u: t + u, lambda v, w: v + w),
    (lambda t, u: t.sum(axis=1, keepdim=True).expand(N, N) * 0.5, lambda v, w: wide(v, 1, np.sum) * 0.5),
    (lambda t, u: (t * u).sum(axis=0, keepdim=True).expand(N, N) * 0.5, lambda v, w: wide(v * w, 0, np.sum) * 0.5),
    (lambda t, u: t.max(axis=1, keepdim=True).expand(N, N), lambda v, w: wide(v, 1, np.max)),
    (lambda t, u: (t @ u) * 0.5, lambda v, w: (v @ w) * 0.5),
    (lambda t, u: t.permute(1, 0), lambda v, w: v.T),
    (lambda t, u: t.flip(1), lambda v, w: v[:, ::-1]),
    (lambda t, u: t[1:3].pad(((1, 1), None)), lambda v, w: np.pad(v[1:3], ((1, 1), (0, 0)))),
    (lambda t, u: t.reshape(2, 8).permute(1, 0).reshape(N, N), lambda v, w: v.reshape(2, 8).T.reshape(N, N)),
    (lambda t, u: t[:, 1:2].expand(N, N), lambda v, w: np.broadcast_to(v[:, 1:2], (N, N))),
    (lambda t, u: t.reshape(N, 2, 2).sum(axis=2, keepdim=True).expand(N, 2, 2).reshape(N, N) * 0.5,
     lambda v, w: np.repeat(v.reshape(N, 2, 2).sum(2), 2, axis=1) * 0.5),
]


def run(ops, leaves, roots):
    """The root nodes of the graph ops builds over leaves: (results, numpy's, the largest value on the way)."""
    ts, vs = [Tensor(v).realize() for v in leaves], [v.astype(np.float64) for v in leaves]
    for op, i, j in ops:
        f, g = OPS[op]
        ts.append(f(ts[i], ts[j]))
        vs.append(g(vs[i], vs[j]))
    out = [ts[q].sum(axis=q % 2) + 0.0 for q in roots]
    Tensor.realize(*out)
    return [o.numpy() for o in out], [vs[q].sum(q % 2) for q in roots], max(np.abs(v).max() for v in vs)


class TestRandomGraphs(unittest.TestCase):
    def check(self, ops, leaves, roots):
        got, want, top = run(ops, leaves, roots)
        for g, w in zip(got, want):       # float32 may cancel to 1e-3 of the largest value in play
            np.testing.assert_allclose(g, w, rtol=1e-2, atol=1e-5 * top + 1e-6, err_msg=f"{ops} {roots}")

    def graphs(self, count):
        for seed in range(SEEDS):
            r = np.random.default_rng(seed)
            leaves = [r.standard_normal((N, N)).astype(np.float32) for _ in range(3)]
            ops = []
            for _ in range(int(r.integers(4, 22))):
                n = 3 + len(ops)
                i, j = (n - 1 - min(int(r.exponential(3)), n - 1) for _ in range(2))
                ops.append((int(r.integers(0, len(OPS))), i, j))
            roots = [2 + len(ops)] + [int(q) for q in r.integers(3, 3 + len(ops), count - 1)]
            with self.subTest(seed=seed):
                self.check(ops, leaves, roots)

    def test_one_result(self):
        self.graphs(1)

    def test_three_results(self):
        self.graphs(3)


if __name__ == "__main__":
    unittest.main()
