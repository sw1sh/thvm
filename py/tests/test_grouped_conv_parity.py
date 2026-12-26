"""Grouped and depthwise conv2d against tinygrad: the output and the gradients of
the input and the weight.  tinygrad splits the channels into (groups, cin) and
sums over (cin, *HW), the groups == 1 unfold with one more axis
(mixin/__init__.py:1235).

    make py && python -m pytest py/tests/test_grouped_conv_parity.py
"""
import unittest

import numpy as np

import helpers


# (name, N, Cin, Cout, H, K, groups)  - Cin = groups * cin_per_group,
# Cout divisible by groups.  depthwise = groups == Cin (and Cout == Cin).
CASES = {
    "groups2":        (2, 4, 6, 8, 3, 2),
    "groups3":        (2, 6, 9, 8, 3, 3),
    "depthwise":      (2, 4, 4, 8, 3, 4),   # groups == Cin == Cout
    "depthwise_mult": (2, 3, 6, 7, 3, 3),   # groups == Cin, Cout = 2*Cin
}


@unittest.skipUnless(helpers.have_tinygrad(), "tinygrad not on path")
class TestGroupedConvParity(unittest.TestCase):
    pass


def _make(name, cfg):
    N, Cin, Cout, H, K, G = cfg

    def test(self):
        import thvm
        import tinygrad

        rng = np.random.default_rng(0)
        X = rng.standard_normal((N, Cin, H, H)).astype(np.float32)
        # weight: (Cout, Cin // groups, K, K)
        W = (rng.standard_normal((Cout, Cin // G, K, K)) * 0.3).astype(np.float32)

        # ---- tinygrad reference (fwd + bwd) ----
        # backward() comes before the output is read: a realized tensor is a
        # buffer, which ends the gradient's walk.
        xt = tinygrad.Tensor(X)
        wt = tinygrad.Tensor(W)
        yt = xt.conv2d(wt, groups=G)
        yt.sum().backward()
        ref = yt.numpy()
        gx_tg = xt.grad.numpy()
        gw_tg = wt.grad.numpy()

        # ---- thvm in-house (fwd + bwd) ----
        xh = thvm.Tensor(X.copy())
        wh = thvm.Tensor(W.copy())
        yh = xh.conv2d(wh, groups=G)
        yh.sum().backward()
        out = np.asarray(yh.numpy(), np.float32).reshape(ref.shape)
        gx_th = np.asarray(xh.grad.numpy(), np.float32).reshape(gx_tg.shape)
        gw_th = np.asarray(wh.grad.numpy(), np.float32).reshape(gw_tg.shape)

        self.assertLess(float(np.abs(out - ref).max()), 1e-3,
                        f"grouped conv {name} fwd diverges from tinygrad")
        self.assertLess(float(np.abs(gx_th - gx_tg).max()), 1e-3,
                        f"grouped conv {name} input-grad diverges from tinygrad")
        self.assertLess(float(np.abs(gw_th - gw_tg).max()), 1e-3,
                        f"grouped conv {name} weight-grad diverges from tinygrad")

    return test


for _n, _c in CASES.items():
    setattr(TestGroupedConvParity, f"test_{_n}", _make(_n, _c))


if __name__ == "__main__":
    unittest.main()
