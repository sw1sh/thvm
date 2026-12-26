"""A transformer encoder block against tinygrad's, from the same weights: the
forward, every gradient, and training under Adam and Muon.

The block: a fused query / key / value projection split into heads by slicing,
batched-matmul attention, a residual and LayerNorm, a two-layer MLP, a residual
and LayerNorm, all from Tensor ops.  A batched matmul reading slices of another
matmul's output unrealized once lost the slices' offsets, so the forward is also
checked against numpy with and without a realize between the two.

    make py && python -m pytest py/tests/test_transformer_block_parity.py
"""
import unittest

import numpy as np

import helpers


# ---- block dims (small, as specified) --------------------------------
B, SEQ, D_MODEL, N_HEADS, D_FF = 2, 8, 16, 2, 32
D_HEAD = D_MODEL // N_HEADS


def _make_weights(seed=0):
    """Full transformer-block weights as numpy, shared by both builds.
    Linear weights are (out, in); applied as x @ W^T + b (tinygrad/thvm)."""
    rng = np.random.default_rng(seed)

    def lin(out_f, in_f):
        bound = 1.0 / np.sqrt(in_f)
        w = rng.uniform(-bound, bound, (out_f, in_f)).astype(np.float32)
        b = rng.uniform(-bound, bound, (out_f,)).astype(np.float32)
        return w, b

    w = {}
    w["qkv_w"], w["qkv_b"] = lin(3 * D_MODEL, D_MODEL)   # fused QKV proj
    w["o_w"], w["o_b"] = lin(D_MODEL, D_MODEL)            # attn output proj
    w["ff1_w"], w["ff1_b"] = lin(D_FF, D_MODEL)           # MLP up
    w["ff2_w"], w["ff2_b"] = lin(D_MODEL, D_FF)           # MLP down
    w["ln1_w"] = rng.uniform(0.5, 1.5, (D_MODEL,)).astype(np.float32)
    w["ln1_b"] = rng.uniform(-0.2, 0.2, (D_MODEL,)).astype(np.float32)
    w["ln2_w"] = rng.uniform(0.5, 1.5, (D_MODEL,)).astype(np.float32)
    w["ln2_b"] = rng.uniform(-0.2, 0.2, (D_MODEL,)).astype(np.float32)
    return w


def _block(leaf, W, X, realize_qkv=False):
    """The block over leaves made by `leaf`: (output, parameters, input).
    realize_qkv realizes q, k and v first, which cuts their gradient."""
    p = {k: leaf(v) for k, v in W.items()}
    x = leaf(X)
    return _forward(p, x, realize_qkv), p, x


def _forward(p, x, realize_qkv=False):
    def linear(t, wn, bn):
        return t.linear(p[wn].transpose(), p[bn])

    def layernorm(t, wn, bn):
        return t.layernorm(axis=-1, eps=1e-5) * p[wn] + p[bn]

    qkv = linear(x, "qkv_w", "qkv_b").reshape(B, SEQ, 3, N_HEADS, D_HEAD)
    q = qkv[:, :, 0].reshape(B, SEQ, N_HEADS, D_HEAD).permute(0, 2, 1, 3)
    k = qkv[:, :, 1].reshape(B, SEQ, N_HEADS, D_HEAD).permute(0, 2, 1, 3)
    v = qkv[:, :, 2].reshape(B, SEQ, N_HEADS, D_HEAD).permute(0, 2, 1, 3)
    if realize_qkv:
        q.realize()
        k.realize()
        v.realize()
    scores = (q @ k.transpose(-2, -1)) * (1.0 / float(np.sqrt(D_HEAD)))
    ctx = scores.softmax(axis=-1) @ v
    ctx = ctx.permute(0, 2, 1, 3).reshape(B, SEQ, D_MODEL)
    h = layernorm(x + linear(ctx, "o_w", "o_b"), "ln1_w", "ln1_b")
    ff = linear(linear(h, "ff1_w", "ff1_b").relu(), "ff2_w", "ff2_b")
    return layernorm(h + ff, "ln2_w", "ln2_b")


def _np_block(W, X):
    """numpy ground-truth forward (no autograd) for the block output."""
    def lin(t, wn, bn):
        return t @ W[wn].T + W[bn]

    def ln(t, wn, bn):
        mu = t.mean(-1, keepdims=True)
        var = t.var(-1, keepdims=True)
        return (t - mu) / np.sqrt(var + 1e-5) * W[wn] + W[bn]

    qkv = lin(X, "qkv_w", "qkv_b").reshape(B, SEQ, 3, N_HEADS, D_HEAD)
    q = qkv[:, :, 0].transpose(0, 2, 1, 3)
    k = qkv[:, :, 1].transpose(0, 2, 1, 3)
    v = qkv[:, :, 2].transpose(0, 2, 1, 3)
    scores = np.einsum("bhid,bhjd->bhij", q, k) / np.sqrt(D_HEAD)
    scores = scores - scores.max(-1, keepdims=True)
    e = np.exp(scores)
    attn = e / e.sum(-1, keepdims=True)
    ctx = np.einsum("bhij,bhjd->bhid", attn, v)
    ctx = ctx.transpose(0, 2, 1, 3).reshape(B, SEQ, D_MODEL)
    h = ln(X + lin(ctx, "o_w", "o_b"), "ln1_w", "ln1_b")
    ff = lin(np.maximum(lin(h, "ff1_w", "ff1_b"), 0.0), "ff2_w", "ff2_b")
    return ln(h + ff, "ln2_w", "ln2_b")


def _relmax(th, tg):
    return float(np.abs(th - tg).max() / (np.abs(tg).max() + 1e-6))


@unittest.skipUnless(helpers.have_tinygrad(), "tinygrad not on path")
class TestTransformerBlockParity(unittest.TestCase):

    def setUp(self):
        self.W = _make_weights(0)
        self.X = (np.random.default_rng(7)
                  .standard_normal((B, SEQ, D_MODEL)).astype(np.float32))

    def _thvm(self, realize_qkv=False):
        import thvm
        return _block(lambda a: thvm.Tensor(a.copy()), self.W, self.X, realize_qkv)

    def _tg(self):
        import tinygrad
        return _block(lambda a: tinygrad.Tensor(a.copy()), self.W, self.X)

    def test_forward_parity(self):
        got, want = self._thvm()[0].numpy(), self._tg()[0].numpy()
        self.assertEqual(got.shape, want.shape)
        self.assertLess(_relmax(got, want), 1e-4)

    def test_forward_matches_numpy(self):
        want = _np_block(self.W, self.X)
        for realize_qkv in (False, True):
            with self.subTest(realize_qkv=realize_qkv):
                self.assertLess(_relmax(self._thvm(realize_qkv)[0].numpy(), want), 1e-4)

    def test_backward_parity(self):
        """The gradient of the input and of every weight."""
        import thvm
        import tinygrad
        oth, pth, xth = self._thvm()
        otg, ptg, xtg = self._tg()
        g0 = np.random.default_rng(5).standard_normal(self.X.shape).astype(np.float32)
        (oth * thvm.Tensor(g0)).sum().backward()
        (otg * tinygrad.Tensor(g0)).sum().backward()
        for name, a, b in [("input", xth, xtg), *((k, pth[k], ptg[k]) for k in self.W)]:
            with self.subTest(name):
                self.assertLess(_relmax(a.grad.numpy(), b.grad.numpy()), 1e-4)


@unittest.skipUnless(helpers.have_tinygrad(), "tinygrad not on path")
class TestTransformerTrain(unittest.TestCase):
    """Training the whole block on a mean squared error, step by step as tinygrad."""

    def _losses(self, fw, opt_name, n_steps=6):
        if fw == "thvm":
            from thvm import Context, Tensor, optim
        else:
            from tinygrad import Context, Tensor
            from tinygrad.nn import optim
        p = {k: Tensor(v.copy()) for k, v in _make_weights(0).items()}
        x, target = (Tensor(np.random.default_rng(seed).standard_normal((B, SEQ, D_MODEL))
                            .astype(np.float32)) for seed in (7, 11))
        opt = getattr(optim, opt_name)(list(p.values()), lr=1e-2)
        losses = []
        with Context(TRAINING=1):
            for _ in range(n_steps):
                opt.zero_grad()
                loss = ((_forward(p, x) - target) ** 2).mean()
                loss.backward()
                # Read before the step writes the parameters the loss reads.
                losses.append(float(loss.numpy()))
                opt.step()
        return np.array(losses)

    def _check(self, opt_name):
        got, want = self._losses("thvm", opt_name), self._losses("tinygrad", opt_name)
        self.assertTrue(np.isfinite(got).all(), got)
        self.assertLess(got[-1], got[0])
        np.testing.assert_allclose(got, want, rtol=1e-3)

    def test_adam(self):
        self._check("Adam")

    def test_muon(self):
        self._check("Muon")


if __name__ == "__main__":
    unittest.main()
