"""Gradients of a convolution's weight through BatchNorm in training mode, against
tinygrad and a float64 finite difference.

sum(BatchNorm(x)) is a constant, as a channel's normalized values sum to 0, so its
gradient is 0 and float32 leaves rounding, more in one reduction order than in
another.  Those cases bound the magnitude well below what a lost mean or variance
adjoint gives (about sum(1 / std)).  tinygrad's own backward graph, scheduled by
thvm through from_tinygrad, separates the schedule from the chain rule.

    make py && python -m pytest py/tests/test_composite_reduce_bwd_parity.py
"""
import unittest

import numpy as np

import helpers


def _conv2d_np(x, w):
    N, Cin, H, Wd = x.shape
    Co, _, kh, kw = w.shape
    oh, ow = H - kh + 1, Wd - kw + 1
    out = np.zeros((N, Co, oh, ow))
    for n in range(N):
        for co in range(Co):
            for i in range(oh):
                for j in range(ow):
                    out[n, co, i, j] = (x[n, :, i:i + kh, j:j + kw] * w[co]).sum()
    return out


def _maxpool_np(a, k=2):
    n, c, h, w = a.shape
    a = a.reshape(n, c, h // k, k, w // k, k)
    return a.max(axis=3).max(axis=4)


def _relu_bn_pool_sum_np(X, w):
    y = np.maximum(_conv2d_np(X, w), 0.0)
    m = y.mean(axis=(0, 2, 3), keepdims=True)
    v = y.var(axis=(0, 2, 3), keepdims=True)
    return _maxpool_np((y - m) / np.sqrt(v + 1e-5), 2).sum()


def _fd_grad(X, W0, eps=1e-6):
    g = np.zeros_like(W0)
    it = np.nditer(W0, flags=["multi_index"])
    while not it.finished:
        mi = it.multi_index
        wp = W0.copy(); wp[mi] += eps
        wm = W0.copy(); wm[mi] -= eps
        g[mi] = (_relu_bn_pool_sum_np(X, wp) - _relu_bn_pool_sum_np(X, wm)) / (2 * eps)
        it.iternext()
    return g


@unittest.skipUnless(helpers.have_tinygrad(), "tinygrad not on path")
class TestCompositeReduceBwdParity(unittest.TestCase):

    def test_relu_bn_train_maxpool_sum_conv_weight_grad_vs_fp64_oracle(self):
        """relu makes ties in a maxpool window (several exact zeros, which BatchNorm
        maps to one value), and tied maxima share the gradient (mixin/gradient.py:10-13)."""
        import thvm
        import thvm.nn as THN
        import tinygrad
        import tinygrad.nn as TGN

        rng = np.random.default_rng(0)
        N, Cin, Cout, H, K = 2, 1, 4, 8, 5
        X = rng.standard_normal((N, Cin, H, H)).astype(np.float64)
        W0 = (rng.standard_normal((Cout, Cin, K, K)) * 0.3).astype(np.float64)
        g_truth = _fd_grad(X, W0)

        Xf = X.astype(np.float32); Wf = W0.astype(np.float32)
        with thvm.Context(TRAINING=1):
            wh = thvm.Tensor(Wf.copy())
            (THN.BatchNorm(Cout)(thvm.Tensor(Xf.copy()).conv2d(wh).relu())
             .max_pool2d().sum().backward())
        g_th = np.asarray(wh.grad.numpy(), np.float64).reshape(W0.shape)

        with tinygrad.Context(TRAINING=1):
            wt = tinygrad.Tensor(Wf.copy())
            (TGN.BatchNorm(Cout)(tinygrad.Tensor(Xf.copy()).conv2d(wt).relu())
             .max_pool2d().sum().backward())
        g_tg = np.asarray(wt.grad.numpy(), np.float64).reshape(W0.shape)

        denom = np.abs(g_truth).max() + 1e-12
        relmax_oracle = np.abs(g_th - g_truth).max() / denom
        relmax_tg = np.abs(g_th - g_tg).max() / denom
        self.assertLess(relmax_oracle, 1e-3,
                        f"thvm vs finite differences relmax={relmax_oracle:.4g}")
        self.assertLess(relmax_tg, 1e-3,
                        f"thvm vs tinygrad relmax={relmax_tg:.4g}")

    def test_conv_relu_bn_train_sum_conv_weight_grad_vs_tinygrad(self):
        """conv -> relu -> BatchNorm -> sum, tinygrad's backward graph run by thvm: the
        gradient is 0, and a lost adjoint would give hundreds."""
        import tinygrad
        import tinygrad.nn as TGN
        from thvm.from_tinygrad import from_tinygrad

        rng = np.random.default_rng(0)
        X = rng.standard_normal((32, 1, 12, 12)).astype(np.float32)
        CW = rng.standard_normal((8, 1, 3, 3)).astype(np.float32)

        with tinygrad.Context(TRAINING=1):
            w = tinygrad.Tensor(CW)
            y = tinygrad.Tensor(X).conv2d(w).relu()
            y = TGN.BatchNorm(8)(y)
            loss = y.sum()
            loss.backward()

        g_tg = np.abs(w.grad.numpy()).sum()
        g_th = np.abs(from_tinygrad(w.grad).numpy()).sum()
        self.assertLess(g_th, 1.0,
                        f"|grad| sums to {g_th:.6g} in thvm, {g_tg:.6g} in tinygrad")

    def test_bn_train_grad_per_element_thvm_native_vs_tinygrad(self):
        """The same by thvm's own chain rule, element by element."""
        import thvm
        import thvm.nn as THN
        import tinygrad
        import tinygrad.nn as TGN

        rng = np.random.default_rng(0)
        X = rng.standard_normal((32, 1, 12, 12)).astype(np.float32)
        CW = rng.standard_normal((8, 1, 3, 3)).astype(np.float32)

        with tinygrad.Context(TRAINING=1):
            wt = tinygrad.Tensor(CW)
            TGN.BatchNorm(8)(tinygrad.Tensor(X).conv2d(wt).relu()).sum().backward()
            g_tg = wt.grad.numpy()

        with thvm.Context(TRAINING=1):
            wh = thvm.Tensor(CW)
            THN.BatchNorm(8)(thvm.Tensor(X).conv2d(wh).relu()).sum().backward()
            g_th = wh.grad.numpy().reshape(g_tg.shape)

        self.assertLess(float(np.abs(g_th).max()), 1.0,
                        f"largest |grad| {np.abs(g_th).max():.6g} in thvm, "
                        f"{np.abs(g_tg).max():.6g} in tinygrad")

    def test_bn_train_only_sum_grad_vs_tinygrad(self):
        """BatchNorm -> sum alone, tinygrad's backward graph run by thvm; a lost adjoint
        would give about 2.5e4 here."""
        import tinygrad
        import tinygrad.nn as TGN
        from thvm.from_tinygrad import from_tinygrad

        rng = np.random.default_rng(0)
        W = rng.standard_normal((32, 8, 10, 10)).astype(np.float32)

        with tinygrad.Context(TRAINING=1):
            w = tinygrad.Tensor(W)
            loss = TGN.BatchNorm(8)(w).sum()
            loss.backward()

        g_tg = np.abs(w.grad.numpy()).sum()
        g_th = np.abs(from_tinygrad(w.grad).numpy()).sum()
        self.assertLess(g_th, 10.0,
                        f"|grad| sums to {g_th:.6g} in thvm, {g_tg:.6g} in tinygrad")


if __name__ == "__main__":
    unittest.main()
