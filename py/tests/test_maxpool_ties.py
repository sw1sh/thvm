"""The gradient of a max pool splits evenly over the ties of each window.

tinygrad's rule (mixin/gradient.py:10-13) divides the mask of the maxima by its
count.  The forward window max and the mask each read the pooled value: were the
two reads to differ in one bit, a window's count would be 0 and its gradient NaN.
Every window here has ties, exact in float32 (small integers, zeros after a relu),
and a value computed on the way (a sum, a square root) is pooled twice, once for the
max and once for the mask.

Each case runs on both CPU routes (the C JIT and the UOp walker) in child processes,
at batch 1 and 2, against numpy; with DEV=metal or DEV=cuda also in this process.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_maxpool_ties.py -q
"""
import os
import unittest

import numpy as np

import helpers
from thvm import Tensor

R = np.random.default_rng(3)
X = R.integers(-1, 3, (2, 3, 8, 8)).astype(np.float32)
Y = R.integers(0, 3, (2, 1, 7, 7)).astype(np.float32)
W = R.integers(-1, 2, (2, 1, 2, 2)).astype(np.float32)
G = R.integers(1, 5, (2, 3, 8, 8)).astype(np.float32)


def _pool(a, k, stride):
    """The maxima of a's k x k windows, and the gradient of sum(maxima * g) for a g."""
    n = (a.shape[2] - k) // stride + 1
    out, wins = np.zeros((*a.shape[:2], n, n)), []
    for i in range(n):
        for j in range(n):
            at = np.s_[:, :, i * stride:i * stride + k, j * stride:j * stride + k]
            out[:, :, i, j] = a[at].max(axis=(2, 3))
            wins.append((i, j, at, a[at] == a[at].max(axis=(2, 3), keepdims=True)))
    assert max(m.sum(axis=(2, 3)).max() for *_, m in wins) > 1, "no ties"

    def back(g):
        d = np.zeros(a.shape)
        for i, j, at, m in wins:
            d[at] += m / m.sum(axis=(2, 3), keepdims=True) * g[:, :, i, j][:, :, None, None]
        return d
    return out, back


def _check(got, want):
    np.testing.assert_allclose(got.numpy(), want, rtol=2e-6, atol=2e-6)


def _leaf(n, k, stride, size=8):
    # Axes of 6 the CPU computes whole, each lane its own terms (rmu_fold_unrolled).
    a = X[:n, :, :size, :size]
    x, (out, back) = Tensor(a), _pool(a.astype(np.float64), k, stride)
    g = G[:n, :, :out.shape[2], :out.shape[3]]
    y = x.max_pool2d((k, k), stride=stride)
    (y * Tensor(g)).sum().backward()
    _check(y, out)
    _check(x.grad, back(g))


def _computed(n, k, stride):
    # sqrt(relu(x) + 1) * 3: a value the max and the mask could each compute again.
    a = np.sqrt(np.maximum(X[:n].astype(np.float64), 0) + 1) * 3
    x, (out, back) = Tensor(X[:n]), _pool(a.astype(np.float32).astype(np.float64), k, stride)
    g = G[:n, :, :out.shape[2], :out.shape[3]]
    y = ((x.relu() + 1).sqrt() * 3).max_pool2d((k, k), stride=stride)
    (y * Tensor(g)).sum().backward()
    _check(y, out)
    _check(x.grad, back(g) * (X[:n] > 0) * 9 / (2 * a))


def _conv_weight(n, batchnorm):
    # The gradient of a convolution's weights and input under a relu and a max pool.
    x, w = Tensor(Y[:n]), Tensor(W)
    u = np.stack([sum(W[c, 0, p, q] * Y[:n, 0, p:p + 6, q:q + 6].astype(np.float64) for p in range(2) for q in range(2))
                  for c in range(2)], axis=1)
    s = np.array([2.0, 0.5]).reshape(1, 2, 1, 1) if batchnorm else np.ones((1, 2, 1, 1))
    t = x.conv2d(w)
    a = np.maximum(u * s, 0)
    out, back = _pool(a, 2, 2)
    g = G[:n, :2, :3, :3]
    if batchnorm:
        t = t * Tensor(s.astype(np.float32))
    y = t.relu().max_pool2d((2, 2))
    (y * Tensor(g)).sum().backward()
    d = back(g) * (u > 0) * s
    _check(y, out)
    _check(w.grad, np.stack([[[[(d[:, c] * Y[:n, 0, p:p + 6, q:q + 6]).sum() for q in range(2)] for p in range(2)]]
                             for c in range(2)]))
    dx = np.zeros((n, 1, 7, 7))
    for c in range(2):
        for p in range(2):
            for q in range(2):
                dx[:, 0, p:p + 6, q:q + 6] += W[c, 0, p, q] * d[:, c]
    _check(x.grad, dx)


def _used_twice(n):
    # The pooled value is read again outside the pool.
    x = Tensor(X[:n])
    h = x.relu() * 0.5
    ((h.max_pool2d((2, 2)) * 3).sum() + (h * h).sum()).backward()
    a = np.maximum(X[:n].astype(np.float64), 0) * 0.5
    _, back = _pool(a, 2, 2)
    _check(x.grad, (back(np.full((n, 3, 4, 4), 3.0)) + 2 * a) * (X[:n] > 0) * 0.5)


ROUTE_CASES = [(f"{name}_n{n}", lambda f=f, n=n: f(n)) for n in (1, 2) for name, f in (
    ("leaf_2x2", lambda n: _leaf(n, 2, 2)), ("leaf_3x3_overlapping", lambda n: _leaf(n, 3, 1)),
    ("leaf_2x2_of_6x6", lambda n: _leaf(n, 2, 2, 6)),
    ("computed_2x2", lambda n: _computed(n, 2, 2)), ("computed_3x3_overlapping", lambda n: _computed(n, 3, 1)),
    ("conv_weight", lambda n: _conv_weight(n, False)), ("conv_scale_weight", lambda n: _conv_weight(n, True)),
    ("used_twice", _used_twice))]


class TestBothRoutes(helpers.BothRoutes, unittest.TestCase):
    MODULE = "test_maxpool_ties"
    ROUTE_CASES = ROUTE_CASES


@unittest.skipUnless(os.environ.get("DEV") in ("metal", "cuda"), "GPU kernels")
class TestGPU(unittest.TestCase):
    def test_values(self):
        for name, case in ROUTE_CASES:
            with self.subTest(name):
                case()


if __name__ == "__main__":
    unittest.main()
