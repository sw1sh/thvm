"""A convolution and its gradients by the input and by the weights against plain numpy ones, on both CPU routes:
BLAS computes their matrix products for one image at a time (backend/cpu/blas_slices.c).  Every value is a small
whole number, so the sums are exact in any order and the results are equal, not close.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_conv_blas.py -q
"""
import unittest

import numpy as np

import helpers
from thvm import GlobalCounters, Tensor, TinyJit


def whole(rng, *shape):
    return rng.integers(-3, 4, shape).astype(np.float32)


def conv(x, w, r, stride, padding, dilation, groups):
    """y = conv2d(x, w) and d (r * y).sum() / dx and / dw, one output pixel at a time."""
    (n, ci, h, wd), (co, cg, kh, kw) = x.shape, w.shape
    (ph, pw), g = padding, co // groups
    big = np.pad(x, ((0, 0), (0, 0), (ph, ph), (pw, pw)))
    y, dx, dw = np.zeros_like(r), np.zeros_like(big), np.zeros_like(w)
    for i in range(r.shape[2]):
        for j in range(r.shape[3]):
            t, l = i * stride, j * stride
            for k in range(groups):
                o = slice(k * g, (k + 1) * g)
                at = (slice(None), slice(k * cg, (k + 1) * cg), slice(t, t + (kh - 1) * dilation + 1, dilation),
                      slice(l, l + (kw - 1) * dilation + 1, dilation))
                y[:, o, i, j] = np.einsum("nchw,ochw->no", big[at], w[o])
                dx[at] += np.einsum("no,ochw->nchw", r[:, o, i, j], w[o])
                dw[o] += np.einsum("no,nchw->ochw", r[:, o, i, j], big[at])
    return y, dx[:, :, ph:ph + h, pw:pw + wd], dw


def check(shape, co, kernel, stride=1, padding=(0, 0), dilation=1, groups=1, relu=False, jit=False):
    """With relu, relu(conv2d(relu(x), w)): the kernels hold more than the product."""
    rng = np.random.default_rng(0)
    kh, kw = kernel
    x, w = whole(rng, *shape), whole(rng, co, shape[1] // groups, kh, kw)
    size = [(shape[2 + i] + 2 * padding[i] - dilation * (kernel[i] - 1) - 1) // stride + 1 for i in range(2)]
    r = whole(rng, shape[0], co, *size)
    tr = Tensor(r).realize()

    def step(t, tw):
        t.grad = tw.grad = None
        y = (t.relu() if relu else t).conv2d(tw, stride=stride, padding=padding, dilation=dilation, groups=groups)
        y = y.relu() if relu else y
        (y * tr).sum().backward()
        Tensor.realize(y, t.grad, tw.grad)
        return y, t.grad, tw.grad
    f = TinyJit(step) if jit else step
    for i in range(4 if jit else 1):
        at = x * (i + 1)
        y, dx, dw = conv(np.maximum(at, 0) if relu else at, w, r, stride, padding, dilation, groups)
        if relu:
            _, dx, dw = conv(np.maximum(at, 0), w, r * (y > 0), stride, padding, dilation, groups)
            y, dx = np.maximum(y, 0), dx * (at > 0)
        for name, got, want in zip(("y", "dx", "dw"), f(Tensor(at).realize(), Tensor(w).realize()), (y, dx, dw)):
            np.testing.assert_array_equal(got.numpy(), want,
                                          str((name, shape, co, kernel, stride, padding, dilation, groups, relu, i)))


def case_plain():      check((4, 6, 12, 12), 8, (3, 3))
def case_five():       check((3, 8, 14, 13), 9, (5, 5), padding=(2, 2))
def case_padded():     check((4, 6, 12, 11), 8, (3, 3), padding=(1, 1))
def case_uneven():     check((4, 6, 12, 11), 8, (1, 3), padding=(0, 1))
def case_stride():     check((4, 6, 12, 11), 8, (3, 3), stride=2, padding=(1, 1))
def case_dilation():   check((4, 6, 13, 12), 8, (3, 3), dilation=2)
def case_groups():     check((4, 8, 12, 12), 12, (3, 3), groups=4, padding=(1, 1))
def case_two_groups(): check((4, 8, 12, 12), 16, (3, 3), groups=2, padding=(1, 1))
def case_depthwise():  check((4, 8, 12, 12), 8, (3, 3), groups=8, padding=(1, 1))
def case_one_image():  check((1, 6, 12, 12), 8, (3, 3), padding=(1, 1))
def case_one_output(): check((4, 6, 12, 12), 1, (3, 3), padding=(1, 1))
def case_one_place():  check((9, 6, 3, 3), 8, (3, 3))
def case_wide():       check((3, 9, 7, 40), 17, (3, 5), padding=(1, 2))
def case_deep():       check((3, 33, 6, 5), 20, (3, 3), padding=(1, 1))
def case_stride_3():   check((4, 6, 14, 15), 8, (2, 4), stride=3, padding=(1, 1))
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
    MODULE = "test_conv_blas"
    ROUTE_CASES = ROUTE_CASES


if __name__ == "__main__":
    unittest.main()
