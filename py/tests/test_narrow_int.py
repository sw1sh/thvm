"""An 8- or 16-bit integer sum, product or negation wraps to its dtype inside a kernel.

C computes char and short arithmetic in an int, so int8 100 + 100 fused with a cast to int32 was
200, a compare or a max read the carry too, and the same value realized first was -56, as numpy
and PyTorch have it.  tinygrad's C kernels leave the carry; its folder (exec_alu,
uop/ops.py:1192-1197) and its LLVM kernels wrap.  Each case runs against numpy on both CPU routes
(the C JIT and the UOp walker) in child processes; with DEV=metal or DEV=cuda also in this process.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_narrow_int.py -q
"""
import os
import unittest

import numpy as np

import helpers
from thvm import Tensor, dtypes

NARROW = (np.int8, np.uint8, np.int16, np.uint16)


def _abc(dt):
    info, rng = np.iinfo(dt), np.random.default_rng(0)
    a, b, c = (rng.integers(info.min, info.max, 64, dtype=dt, endpoint=True) for _ in range(3))
    a[:4], b[:4] = (info.max, info.min, info.max, info.min), (info.max, info.min, 1, 1)
    return a, b, c


def _check(f, g=None):
    """f over Tensors equals g (or f) over numpy arrays, for every narrow dtype."""
    for dt in NARROW:
        with np.errstate(over="ignore"):
            want = np.asarray((g or f)(*_abc(dt)))
        got = f(*(Tensor(x) for x in _abc(dt))).numpy()
        np.testing.assert_array_equal(got, want, err_msg=dt.__name__)


def case_cast():
    for to in (dtypes.int32, dtypes.uint32, dtypes.int64, dtypes.float32):
        _check(lambda a, b, c: (a + b).cast(to), lambda a, b, c: (a + b).astype(to.np_dtype))
        _check(lambda a, b, c: (a * b).cast(to), lambda a, b, c: (a * b).astype(to.np_dtype))
        _check(lambda a, b, c: (-a).cast(to), lambda a, b, c: (-a).astype(to.np_dtype))
        _check(lambda a, b, c: ((a + b) * c - a).cast(to), lambda a, b, c: ((a + b) * c - a).astype(to.np_dtype))


def case_compare():
    _check(lambda a, b, c: a + b < c)
    _check(lambda a, b, c: a * b == c)
    _check(lambda a, b, c: (-a < c))
    _check(lambda a, b, c: (a + b < c).where(a + b, c), lambda a, b, c: np.where(a + b < c, a + b, c))


def case_reduce():
    _check(lambda a, b, c: (a + b).max())
    _check(lambda a, b, c: (a * b).cast(dtypes.int32).sum(), lambda a, b, c: (a * b).astype(np.int32).sum(dtype=np.int32))
    _check(lambda a, b, c: (a * b).reshape(8, 8).max(axis=1))


def case_bits():
    _check(lambda a, b, c: ((a + b) & c).cast(dtypes.int32), lambda a, b, c: ((a + b) & c).astype(np.int32))
    _check(lambda a, b, c: ((a + b) ^ c).cast(dtypes.int32), lambda a, b, c: ((a + b) ^ c).astype(np.int32))
    _check(lambda a, b, c: ((a + b) >> 1).cast(dtypes.int32), lambda a, b, c: ((a + b) >> 1).astype(np.int32))


def case_bitcast():
    a, b, _ = _abc(np.uint8)
    x, y = Tensor(a), Tensor(b)
    np.testing.assert_array_equal((x.bitcast(dtypes.int8) < 0).numpy(), a.view(np.int8) < 0)
    np.testing.assert_array_equal((x + y).bitcast(dtypes.int8).cast(dtypes.int32).numpy(),
                                  (a + b).view(np.int8).astype(np.int32))
    u = np.array([0, 1, 1 << 31, (1 << 32) - 1], np.uint32)
    np.testing.assert_array_equal((Tensor(u).bitcast(dtypes.int32) < 1).numpy(), u.view(np.int32) < 1)
    np.testing.assert_array_equal((Tensor(u.view(np.int32)).bitcast(dtypes.uint32) < 1).numpy(), u < 1)


ROUTE_CASES = [(n[5:], f) for n, f in sorted(globals().items()) if n.startswith("case_")]


class TestBothRoutes(helpers.BothRoutes, unittest.TestCase):
    MODULE = "test_narrow_int"
    ROUTE_CASES = ROUTE_CASES


@unittest.skipUnless(os.environ.get("DEV") in ("metal", "cuda"), "GPU kernels")
class TestGpu(unittest.TestCase):
    def test_values(self):
        for name, case in ROUTE_CASES:
            with self.subTest(case=name):
                case()


if __name__ == "__main__":
    unittest.main()
