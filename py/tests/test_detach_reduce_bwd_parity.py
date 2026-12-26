"""Gradients of a reduce over a broadcast, with a DETACH in the graph or a batch of
one, against tinygrad.

  - detach() ends the gradient's walk (tinygrad mixin/gradient.py drops
    Ops.DETACH), also over a reduce.
  - A reduce over several axes, one of them of extent 1, whose body holds another
    reduce keeps that reduce's adjoint.
  - A maxpool's gradient divides by a count of ties, itself a reduce; fused into a
    convolution's weight gradient it stays finite for a batch of one.

    make py && python -m pytest py/tests/test_detach_reduce_bwd_parity.py
"""
import unittest

import numpy as np

import helpers


def _thvm_grad(build):
    import thvm
    x = build(thvm.Tensor, lambda t: t, lambda t: t.detach())
    return np.asarray(x.grad.numpy(), dtype=np.float32).reshape(-1)


def _tg_grad(build):
    from tinygrad import Tensor
    x = build(Tensor, lambda t: t, lambda t: t.detach())
    return np.asarray(x.grad.numpy(), dtype=np.float32).reshape(-1)


@unittest.skipUnless(helpers.have_tinygrad(), "tinygrad not on path")
class TestDetachReduceBwdParity(unittest.TestCase):
    def _assert_parity(self, build, tol=1e-4):
        g_thvm = _thvm_grad(build)
        g_tg = _tg_grad(build)
        self.assertEqual(g_thvm.shape, g_tg.shape)
        self.assertLess(float(np.abs(g_thvm - g_tg).max()), tol,
                        f"thvm {g_thvm} vs tinygrad {g_tg}")

    # --- DETACH ends the gradient's walk ---
    def test_detach_cut_scalar_mean(self):
        # loss = ((x - mean) * mean.detach()).sum(); scalar mean over all.
        X = np.random.default_rng(0).standard_normal((4,)).astype(np.float32)

        def build(T, rg, detach):
            x = rg(T(X)); m = x.mean(); a = x - m
            d = detach(x.mean())
            (a * d).sum().backward()
            return x
        self._assert_parity(build)

    def test_detach_cut_over_reduce(self):
        # loss = (x * s.detach()).sum() where s = x.sum(): the gradient is s, not
        # the 2 * s that a detached reduce passing its gradient on gives.
        X = np.random.default_rng(2).standard_normal((3,)).astype(np.float32)

        def build(T, rg, detach):
            x = rg(T(X)); s = x.sum()
            (x * detach(s)).sum().backward()
            return x
        self._assert_parity(build)

    def test_detach_cut_single_bcast_axis(self):
        # 2D, reduce over axis 0 only (one broadcast axis) - DETACH cut.
        X = np.random.default_rng(0).standard_normal((3, 2)).astype(np.float32)

        def build(T, rg, detach):
            x = rg(T(X)); m = x.mean(axis=0); a = x - m.reshape(1, 2)
            d = detach(x.mean(axis=0)).reshape(1, 2)
            (a * d).sum().backward()
            return x
        self._assert_parity(build)

    def test_detach_cut_multiaxis_n2(self):
        # 4D, reduce over (0,2,3), batch N=2 (no size-1 reduce axis).
        X = np.random.default_rng(0).standard_normal(
            (2, 3, 2, 2)).astype(np.float32)

        def build(T, rg, detach):
            x = rg(T(X)); m = x.mean(axis=(0, 2, 3)); a = x - m.reshape(1, 3, 1, 1)
            d = detach(x.mean(axis=(0, 2, 3))).reshape(1, 3, 1, 1)
            (a * d).sum().backward()
            return x
        self._assert_parity(build)

    # --- a batch of one: a reduce axis of extent 1 around another reduce ---
    def test_detach_reduce_bcast_n1_multiaxis(self):
        # The loss is identically 0, so the gradient is 0 up to rounding; without
        # the live mean's adjoint it is the detached mean.
        X = np.random.default_rng(0).standard_normal(
            (1, 2, 2, 2)).astype(np.float32)

        def build(T, rg, detach):
            x = rg(T(X)); m = x.mean(axis=(0, 2, 3)); a = x - m.reshape(1, 2, 1, 1)
            d = detach(x.mean(axis=(0, 2, 3))).reshape(1, 2, 1, 1)
            (a * d).sum().backward()
            return x
        self._assert_parity(build)

    def test_batchnorm_block_bwd_n1(self):
        # A channel's normalized values sum to 0, so the gradient of
        # sum(BatchNorm(conv(x))) in training mode is 0 and only rounding is left.
        import thvm
        import thvm.nn as THN
        import tinygrad
        import tinygrad.nn as TGN
        rng = np.random.default_rng(0)
        Xn = rng.standard_normal((1, 3, 8, 8)).astype(np.float32)
        Wn = rng.standard_normal((4, 3, 3, 3)).astype(np.float32)

        with thvm.Context(TRAINING=1):
            x = thvm.Tensor(Xn); w = thvm.Tensor(Wn)
            THN.BatchNorm(4)(x.conv2d(w).relu()).sum().backward()
            g_thvm = float(np.abs(w.grad.numpy()).sum())

        with tinygrad.Context(TRAINING=1):
            tx = tinygrad.Tensor(Xn); tw = tinygrad.Tensor(Wn)
            TGN.BatchNorm(4)(tx.conv2d(tw).relu()).sum().backward()
            g_tg = float(np.abs(tw.grad.numpy()).sum())

        self.assertLess(g_thvm, 100.0 * max(g_tg, 1e-4),
                        f"conv1 weight-grad (true=0): thvm {g_thvm} vs "
                        f"tinygrad {g_tg} - reduction-order roundoff on a "
                        f"structurally-zero grad")

    # --- a maxpool's count of ties inside a convolution's weight gradient ---
    def test_relu_bn_maxpool_sum_bwd_n1(self):
        # The MAX rule is (mask / count) * gy (mixin/gradient.py:10-13): a count read
        # as 0 anywhere makes the gradient NaN.
        import thvm
        import thvm.nn as THN
        import tinygrad
        import tinygrad.nn as TGN
        rng = np.random.default_rng(0)
        Xn = rng.standard_normal((1, 3, 8, 8)).astype(np.float32)
        Wn = rng.standard_normal((4, 3, 3, 3)).astype(np.float32)

        with thvm.Context(TRAINING=1):
            x = thvm.Tensor(Xn); w = thvm.Tensor(Wn)
            THN.BatchNorm(4)(x.conv2d(w).relu()).max_pool2d((2, 2)).sum().backward()
            g_thvm = w.grad.numpy()

        with tinygrad.Context(TRAINING=1):
            tx = tinygrad.Tensor(Xn); tw = tinygrad.Tensor(Wn)
            TGN.BatchNorm(4)(tx.conv2d(tw).relu()).max_pool2d((2, 2)).sum() \
                .backward()
            g_tg = tw.grad.numpy()

        self.assertFalse(bool(np.isnan(g_thvm).any()),
                         "relu->BN->maxpool->sum conv-weight grad is NaN")
        self.assertLess(float(np.abs(g_thvm - g_tg).max()), 1e-3,
                        f"thvm {g_thvm.reshape(-1)[:4]} vs "
                        f"tinygrad {g_tg.reshape(-1)[:4]}")

    def test_relu_maxpool_sum_bwd_n1(self):
        # The same without a normalization layer.
        import thvm
        import tinygrad
        rng = np.random.default_rng(0)
        Xn = rng.standard_normal((1, 3, 8, 8)).astype(np.float32)
        Wn = rng.standard_normal((4, 3, 3, 3)).astype(np.float32)

        x = thvm.Tensor(Xn); w = thvm.Tensor(Wn)
        x.conv2d(w).relu().max_pool2d((2, 2)).sum().backward()
        g_thvm = w.grad.numpy()

        tx = tinygrad.Tensor(Xn); tw = tinygrad.Tensor(Wn)
        tx.conv2d(tw).relu().max_pool2d((2, 2)).sum().backward()
        g_tg = tw.grad.numpy()

        self.assertFalse(bool(np.isnan(g_thvm).any()),
                         "relu->maxpool->sum conv-weight grad is NaN")
        self.assertLess(float(np.abs(g_thvm - g_tg).max()), 1e-3,
                        f"thvm {g_thvm.reshape(-1)[:4]} vs "
                        f"tinygrad {g_tg.reshape(-1)[:4]}")

    def test_relu_groupnorm_maxpool_sum_bwd_n2(self):
        # The same with a mean and a variance per group ahead of the pool.
        import thvm
        import tinygrad
        rng = np.random.default_rng(0)
        Xn = rng.standard_normal((2, 3, 8, 8)).astype(np.float32)
        Wn = rng.standard_normal((4, 3, 3, 3)).astype(np.float32)
        G = 2

        def gn(y, T):
            n, c, h, ww = y.shape
            yg = y.reshape(n, T, c // T, h, ww)
            mu = yg.mean(axis=(2, 3, 4), keepdim=True)
            var = ((yg - mu) * (yg - mu)).mean(axis=(2, 3, 4), keepdim=True)
            yn = (yg - mu) * ((var + 1e-5).rsqrt())
            return yn.reshape(n, c, h, ww)

        x = thvm.Tensor(Xn); w = thvm.Tensor(Wn)
        gn(x.conv2d(w).relu(), G).max_pool2d((2, 2)).sum().backward()
        g_thvm = w.grad.numpy()

        tx = tinygrad.Tensor(Xn); tw = tinygrad.Tensor(Wn)
        gn(tx.conv2d(tw).relu(), G).max_pool2d((2, 2)).sum().backward()
        g_tg = tw.grad.numpy()

        self.assertFalse(bool(np.isnan(g_thvm).any()),
                         "relu->groupnorm(2)->maxpool->sum conv-weight grad "
                         "is NaN")
        self.assertLess(float(np.abs(g_thvm - g_tg).max()), 1e-3,
                        f"thvm {g_thvm.reshape(-1)[:4]} vs "
                        f"tinygrad {g_tg.reshape(-1)[:4]}")


if __name__ == "__main__":
    unittest.main()
