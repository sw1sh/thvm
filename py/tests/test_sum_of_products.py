"""A sum of float32 products of padded loads rounds once per term on the CPU (THVM_MAC, src/codegen/render_uop.c).

The compiled kernel and the UOp walker both fuse those, and both add any other product plainly (a ReLU's
select, an exponential), so the two CPU routes give the same bits for each case here.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_sum_of_products.py -q
"""
import unittest

import numpy as np

import helpers
from thvm import Tensor

_R = np.random.default_rng(1)
A = _R.standard_normal((7, 33, 65)).astype(np.float32)
B = _R.standard_normal((7, 33, 65)).astype(np.float32)
W = _R.standard_normal((4, 3, 3, 3)).astype(np.float32)
IM = _R.standard_normal((2, 3, 12, 13)).astype(np.float32)


def _near(f, want):
    got = f().numpy()
    print("BITS", got.dtype, got.tobytes().hex())
    np.testing.assert_allclose(got, want.astype(np.float32), rtol=2e-4, atol=2e-5)


def case_dot():
    _near(lambda: (Tensor(A) * Tensor(B)).sum(), (A.astype(np.float64) * B).sum())


def case_rows():
    _near(lambda: (Tensor(A) * Tensor(B)).sum(2), (A.astype(np.float64) * B).sum(2))


def case_columns():
    _near(lambda: (Tensor(A) * Tensor(B)).sum(0), (A.astype(np.float64) * B).sum(0))


def case_three_factors():
    _near(lambda: (Tensor(A) * Tensor(B) * Tensor(A)).sum(1), (A.astype(np.float64) * B * A).sum(1))


def _conv(im, w, groups=1):
    im = np.pad(im.astype(np.float64), ((0, 0), (0, 0), (1, 1), (1, 1)))
    c = im.shape[1] // groups
    return np.array([[[[(im[n, o * groups // len(w) * c:][:c, i:i + 3, j:j + 3] * w[o]).sum() for j in range(im.shape[3] - 2)]
                       for i in range(im.shape[2] - 2)] for o in range(len(w))] for n in range(len(im))])


def case_padded_conv():
    _near(lambda: Tensor(IM).conv2d(Tensor(W), padding=1).relu(), np.maximum(_conv(IM, W), 0))


def case_padded_depthwise_conv():
    _near(lambda: Tensor(IM).conv2d(Tensor(W[:3, :1]), groups=3, padding=1), _conv(IM, W[:3, :1], 3))


def case_padded_conv_weight_gradient():
    # d sum(conv ** 2) / d w[o, c, k, l] = 2 sum over windows of out * the padded input shifted by (k, l)
    pad, out = np.pad(IM.astype(np.float64), ((0, 0), (0, 0), (1, 1), (1, 1))), _conv(IM, W)
    want = np.array([[[[2 * (out[:, o] * pad[:, c, k:k + 12, l:l + 13]).sum() for l in range(3)] for k in range(3)]
                      for c in range(3)] for o in range(4)])

    def grad():
        w = Tensor(W).realize()
        return (Tensor(IM).conv2d(w, padding=1) ** 2).sum().gradient(w)[0]
    _near(grad, want)


def case_relu_product():
    _near(lambda: (Tensor(A).relu() * Tensor(B)).sum(2), (np.maximum(A.astype(np.float64), 0) * B).sum(2))


def case_with_exponentials():
    # 16 long: the kernel computes each row's products into an array first.
    a, b = A[:, :, :16], B[:, :, :16]
    _near(lambda: (Tensor(a).exp2() * Tensor(b)).sum(2), (np.exp2(a.astype(np.float64)) * b).sum(2))


def case_scaled_and_shifted():
    _near(lambda: (Tensor(A) * Tensor(B)).sum(1) * 0.5 + 1, (A.astype(np.float64) * B).sum(1) * 0.5 + 1)


ROUTE_CASES = [(n[5:], f) for n, f in sorted(globals().items()) if n.startswith("case_")]


class TestBothRoutes(helpers.BothRoutes, unittest.TestCase):
    MODULE = "test_sum_of_products"
    ROUTE_CASES = ROUTE_CASES

    def test_the_routes_agree_bit_for_bit(self):
        jit, walker = ([ln for ln in self._run_routes(w).stdout.splitlines() if ln.startswith("BITS ")]
                       for w in ("0", "1000000000"))
        self.assertEqual(len(jit), len(ROUTE_CASES))
        self.assertEqual(jit, walker)


if __name__ == "__main__":
    unittest.main()
