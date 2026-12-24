"""The gradient of a convolution by its input against a plain numpy one, on both CPU routes: one kernel, as in
tinygrad, whose matrix product BLAS computes for one image at a time (backend/cpu/blas_slices.c).  Every
value is a small whole number, so the sums are exact in any order and the gradients are equal, not close.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_conv_data_grad.py -q
"""
import unittest

import numpy as np

import helpers
from thvm import GlobalCounters, Tensor, TinyJit


def whole(rng, *shape):
    return rng.integers(-3, 4, shape).astype(np.float32)


def data_grad(r, w, shape, stride, padding, dilation, groups):
    """d (r * conv2d(x, w)).sum() / dx, one output pixel at a time."""
    (n, ci, h, wd), (co, cg, kh, kw) = shape, w.shape
    (ph, pw), g = padding, co // groups
    out = np.zeros((n, ci, h + 2 * ph, wd + 2 * pw), np.float32)
    for y in range(r.shape[2]):
        for x in range(r.shape[3]):
            for k in range(groups):
                at = np.einsum("no,ochw->nchw", r[:, k * g:(k + 1) * g, y, x], w[k * g:(k + 1) * g])
                t, l = y * stride, x * stride
                out[:, k * cg:(k + 1) * cg, t:t + (kh - 1) * dilation + 1:dilation, l:l + (kw - 1) * dilation + 1:dilation] += at
    return out[:, :, ph:ph + h, pw:pw + wd]


def check(shape, co, kernel, stride=1, padding=(0, 0), dilation=1, groups=1, relu=False, jit=False):
    rng = np.random.default_rng(0)
    kh, kw = kernel
    x, w = whole(rng, *shape), whole(rng, co, shape[1] // groups, kh, kw)
    size = [(shape[2 + i] + 2 * padding[i] - dilation * (kernel[i] - 1) - 1) // stride + 1 for i in range(2)]
    r = whole(rng, shape[0], co, *size)
    tw, tr = Tensor(w).realize(), Tensor(r).realize()

    def step(t):
        t.grad = None
        h = t.relu() if relu else t
        (h.conv2d(tw, stride=stride, padding=padding, dilation=dilation, groups=groups) * tr).sum().backward()
        return t.grad.realize()
    want = data_grad(r, w, shape, stride, padding, dilation, groups) * ((x > 0) if relu else 1)
    f = TinyJit(step) if jit else step
    for i in range(4 if jit else 1):
        t = Tensor(x * (i + 1)).realize()   # a scale the mask ignores
        np.testing.assert_array_equal(f(t).numpy(), want, str((shape, co, kernel, stride, padding, dilation, groups, relu, i)))


def case_plain():      check((4, 6, 12, 12), 8, (3, 3))
def case_five():       check((3, 8, 14, 13), 5, (5, 5))
def case_padded():     check((4, 6, 12, 11), 8, (3, 3), padding=(1, 1))
def case_uneven():     check((4, 6, 12, 11), 8, (1, 3), padding=(0, 1))
def case_stride():     check((4, 6, 12, 11), 8, (3, 3), stride=2, padding=(1, 1))
def case_dilation():   check((4, 6, 13, 12), 8, (3, 3), dilation=2)
def case_groups():     check((4, 8, 12, 12), 12, (3, 3), groups=4, padding=(1, 1))
def case_depthwise():  check((4, 8, 12, 12), 8, (3, 3), groups=8, padding=(1, 1))
def case_one_image():  check((1, 6, 12, 12), 8, (3, 3), padding=(1, 1))
def case_one_output(): check((4, 6, 12, 12), 1, (3, 3), padding=(1, 1))
def case_one_tap():    check((4, 6, 12, 12), 8, (1, 1))
def case_masked():     check((4, 6, 12, 12), 8, (3, 3), padding=(1, 1), relu=True)
def case_captured():   check((4, 6, 12, 12), 8, (3, 3), padding=(1, 1), relu=True, jit=True)


def case_one_kernel():
    # The product is no buffer of its own: every window's gradient, 25 times the input here.
    rng = np.random.default_rng(1)
    x, w, r = (Tensor(whole(rng, *s)).realize() for s in ((4, 6, 12, 12), (8, 6, 5, 5), (4, 8, 8, 8)))
    x.conv2d(w).backward(r)
    GlobalCounters.reset()
    x.grad.realize()
    assert GlobalCounters.kernel_count == 1, GlobalCounters.kernel_count


ROUTE_CASES = [(n[5:], f) for n, f in sorted(globals().items()) if n.startswith("case_")]


class TestBothRoutes(helpers.BothRoutes, unittest.TestCase):
    MODULE = "test_conv_data_grad"
    ROUTE_CASES = ROUTE_CASES


if __name__ == "__main__":
    unittest.main()
