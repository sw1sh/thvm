"""The CPU compiles kernels with fp16 and bf16 buffers; it ran them in the UOp walker.

C holds such a buffer as unsigned shorts and computes in float: a load, a store, a CAST and a REDUCE
convert (THVM_HALF_SRC, src/dtype/fp_convert.c).  Every case runs compiled and in the walker, which
must give the same bits, and the elementwise ones are held to NumPy.  Large products run in BLAS
(src/backend/cpu/blas_slices.c), which sums in another order: the bits are compared without it.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_cpu_half.py -q
"""
import unittest

import numpy as np

from helpers import BothRoutes, run_child
from thvm import GlobalCounters, Tensor, dtypes

HALVES = (dtypes.float16, dtypes.bfloat16)


def bits_of(x, dt):
    """x, float32, rounded to nearest even in dt, as uint16 bits."""
    x = np.asarray(x, np.float32)
    if dt == dtypes.float16:
        return x.astype(np.float16).view(np.uint16)
    b = np.atleast_1d(x).view(np.uint32).astype(np.uint64)
    r = ((b + 0x7FFF + ((b >> np.uint64(16)) & np.uint64(1))) >> np.uint64(16)).astype(np.uint16)
    return np.where(np.isnan(np.atleast_1d(x)), ((b >> np.uint64(16)) & np.uint64(0x8000)) | np.uint64(0x7FC0), r
                    ).astype(np.uint16).reshape(x.shape)


def floats_of(b, dt):
    b = np.asarray(b, np.uint16)
    return b.view(np.float16).astype(np.float32) if dt == dtypes.float16 else (b.astype(np.uint32) << 16).view(np.float32)


def data(shape, dt, seed=0):
    """(a stored tensor of dt, its values as float32)"""
    x = np.random.default_rng(seed).normal(size=shape).astype(np.float32)
    return Tensor(x).cast(dt).contiguous().realize(), floats_of(bits_of(x, dt), dt)


def bits(t):
    return t.contiguous().realize().bitcast(dtypes.uint16).numpy()


def check(got, want, dt):
    np.testing.assert_array_equal(bits(got), bits_of(want, dt))
    return bits(got)


def every_pattern(dt):
    """Each of the 65536 stored values, decoded and encoded again.  A NaN stays one; its payload is
    not held, as a copy keeps a signaling one where the walker's double quiets it."""
    b = np.arange(65536, dtype=np.uint16)
    x = Tensor(b).realize().bitcast(dt).contiguous().realize()
    want = floats_of(b, dt)
    got = x.float().numpy()
    np.testing.assert_array_equal(np.isnan(got), np.isnan(want))
    ok = ~np.isnan(want)
    np.testing.assert_array_equal(got[ok].view(np.uint32), want[ok].view(np.uint32))
    back = bits(x * 1.0)
    np.testing.assert_array_equal(back[ok], b[ok])
    np.testing.assert_array_equal(np.isnan(floats_of(back, dt)), ~ok)
    return got.view(np.uint32)[ok], back[ok]


def rounding(dt):
    """Values around the ties, the subnormals and the overflow of dt."""
    b = np.arange(0, 1 << 32, 65521, dtype=np.uint64).astype(np.uint32)
    near = np.array([(e << 23) + m + d for e in range(100, 146) for m in (0, 0x1000, 0x8000, 0x3000, 0x18000, 0x7FF000)
                     for d in (-1, 0, 1)], dtype=np.int64).astype(np.uint32)
    x = np.concatenate([b, near]).view(np.float32)
    x = x[~np.isnan(x)]
    return check(Tensor(x).realize().cast(dt), x, dt)


def elementwise(dt):
    (a, x), (b, y) = data((7, 33), dt), data((7, 33), dt, 1)
    return (check(a + b, x + y, dt), check(a * b, x * y, dt), check(a - 0.5, x - np.float32(0.5), dt),
            check(-a, -x, dt), check(a.maximum(b), np.maximum(x, y), dt), check((a > b).where(a, 0), np.where(x > y, x, 0), dt),
            check(a.abs().sqrt(), np.sqrt(np.abs(x)), dt))


def lanes(dt):
    """Four lanes store at once, a NaN and an overflow among them."""
    x = np.random.default_rng(3).normal(size=(64, 64)).astype(np.float32) * 1000
    x[5, ::7], x[9, 3], x[9, 4], x[10, 1] = np.nan, 70000, -np.inf, -np.nan
    t = Tensor(x).realize()
    got = bits((t * 1.25).cast(dt))
    np.testing.assert_array_equal(np.isnan(floats_of(got, dt)), np.isnan(x))
    ok = ~np.isnan(x)
    np.testing.assert_array_equal(got[ok], bits_of(x * np.float32(1.25), dt)[ok])
    return got


def cast_inside(dt):
    """A CAST rounds in the middle of a kernel, and the store of one rounds once."""
    x = np.random.default_rng(2).normal(size=500).astype(np.float32)
    t = Tensor(x).realize()
    r = floats_of(bits_of(x * np.float32(1.1), dt), dt)
    np.testing.assert_array_equal(((t * 1.1).cast(dt).float() * 3.0).numpy(), r * np.float32(3))
    return check((t * 1.1).cast(dt), x * np.float32(1.1), dt)


def to_and_from_ints(dt):
    a, x = data(300, dt)
    # A product is a float until a store or a CAST rounds it, as on CUDA.
    np.testing.assert_array_equal((a * 50).cast(dtypes.int32).numpy(), (x * np.float32(50)).astype(np.int32))
    n = np.arange(-150, 150, dtype=np.int32)
    b = np.random.default_rng(4).integers(0, 0x7C00, 300).astype(np.uint16)
    np.testing.assert_array_equal((Tensor(b).realize().bitcast(dt).bitcast(dtypes.uint16) + 1).numpy(), b + 1)
    np.testing.assert_array_equal((a * 2).bitcast(dtypes.uint16).numpy(), bits_of(x * np.float32(2), dt))
    return check(Tensor(n).realize().cast(dt), n.astype(np.float32), dt)


def views(dt):
    a, x = data((12, 10), dt)
    c = a.permute(1, 0).flip(0)[2:9, ::3]
    w = x.T[::-1][2:9, ::3]
    p = (a.pad(((1, 2), (0, 3))) + 1.0)
    base = Tensor.zeros(12, 10, dtype=dt).contiguous().realize()
    base[3:6, 2:7].assign(a[0:3, 1:6] * 2.0).realize()
    want = np.zeros((12, 10), np.float32)
    want[3:6, 2:7] = x[0:3, 1:6] * 2
    return (check(c * 1.5, w * np.float32(1.5), dt), check(p, np.pad(x, ((1, 2), (0, 3))) + np.float32(1), dt),
            check(base, want, dt))


def reductions(dt):
    a, x = data((40, 130), dt)
    out = []
    for axis in (None, 0, 1):
        s, w = a.sum(axis=axis).float().numpy(), x.sum(axis=axis, dtype=np.float64)
        np.testing.assert_allclose(s, w, rtol=2e-2, atol=2e-1)
        np.testing.assert_array_equal(a.max(axis=axis).float().numpy(), x.max(axis=axis))
        out += [s, a.max(axis=axis).float().numpy(), a.mean(axis=axis).float().numpy()]
    out.append((a.max(axis=1, keepdim=True) * a).float().numpy())
    return out


def products(dt):
    (a, x), (b, y) = data((9, 20), dt), data((20, 11), dt, 1)
    m = (a @ b).float().numpy()
    np.testing.assert_allclose(m, x @ y, rtol=2e-2, atol=1e-1)
    (i, u), (k, v) = data((2, 3, 9, 9), dt, 2), data((4, 3, 3, 3), dt, 3)
    c = i.conv2d(k, padding=1).float().numpy()
    want = np.zeros_like(c, dtype=np.float64)
    up = np.pad(u, ((0, 0), (0, 0), (1, 1), (1, 1)))
    for r in range(9):
        for s in range(9):
            want[:, :, r, s] = np.einsum("nchw,kchw->nk", up[:, :, r:r + 3, s:s + 3], v)
    np.testing.assert_allclose(c, want, rtol=3e-2, atol=1e-1)
    return m, c, (a.float() @ b.float()).numpy()


def large_products(dt):
    """Products BLAS takes, their operands decoded to floats."""
    (a, x), (b, y), (c, z) = data((40, 64), dt), data((64, 48), dt, 1), data((48,), dt, 2)
    tol = dict(rtol=2e-2, atol=2e-1)
    m, t, f = (a @ b).float().numpy(), (b.T @ a.T).float().numpy(), (a @ b + c).relu().float().numpy()
    np.testing.assert_allclose(m, x @ y, **tol)
    np.testing.assert_allclose(t, (x @ y).T, **tol)
    np.testing.assert_allclose(f, np.maximum(x @ y + z, 0), **tol)
    wide = a.matmul(b, dtype=dtypes.float32)
    assert wide.dtype == dtypes.float32
    np.testing.assert_allclose(wide.numpy(), x @ y, rtol=1e-4, atol=1e-4)
    (p, u), (q, v) = data((3, 2, 20, 24), dt, 3), data((3, 2, 24, 28), dt, 4)
    h = (p @ q).float().numpy()
    np.testing.assert_allclose(h, u @ v, **tol)
    (i, _), (k, _) = data((2, 8, 16, 16), dt, 5), data((16, 8, 3, 3), dt, 6)
    grads = []
    for s, w in ((i, k), (i.float().contiguous().realize(), k.float().contiguous().realize())):
        o = s.conv2d(w, padding=1)
        grads.append([r.float().numpy() for r in (o, *o.float().square().mean().gradient(s, w))])
    for r, want in zip(*grads):
        np.testing.assert_allclose(r, want, rtol=5e-2, atol=5e-2 * np.abs(want).max())
    return m, t, f, h, wide.numpy(), *grads[0]


def compares(dt):
    (a, x), (b, y) = data((9, 40), dt), data((9, 40), dt, 1)
    mixed = (a < 0).where(a, b).contiguous().realize()
    z = np.where(x < 0, x, y)
    np.testing.assert_array_equal(((a < b) | (a == mixed)).numpy(), (x < y) | (x == z))
    np.testing.assert_array_equal((a > 0.5).numpy(), x > 0.5)
    return check(a.relu(), np.maximum(x, 0), dt), check(a.maximum(b), np.maximum(x, y), dt)


def constants_alone(dt):
    """A sum in dt of a kernel that reads and writes no buffer of dt."""
    s = Tensor.full((3, 5), 0.1, dtype=dt).pad(((0, 0), (1, 2))).sum(axis=1).float().numpy()
    np.testing.assert_allclose(s, 0.5, rtol=2e-2)
    return s


def functions(dt):
    a, x = data((6, 50), dt)
    e = a.exp().float().numpy()
    np.testing.assert_allclose(e, np.exp(x), rtol=2e-2)
    s = a.softmax(axis=1).float().numpy()
    np.testing.assert_allclose(s.sum(axis=1), 1, atol=5e-2)
    return e, s, a.log_softmax(axis=1).float().numpy(), a.sigmoid().float().numpy(), a.sin().float().numpy()


CASES = (every_pattern, rounding, elementwise, lanes, cast_inside, to_and_from_ints, views, reductions, products,
         large_products, compares, constants_alone, functions)
ROUTE_CASES = [(f"{f.__name__} {dt}", lambda f=f, dt=dt: f(dt)) for f in CASES for dt in HALVES]

BITS = r"""
import hashlib
import numpy as np
from test_cpu_half import ROUTE_CASES
for name, f in ROUTE_CASES:
    out = f()
    out = out if isinstance(out, (tuple, list)) else [out]
    print(name, hashlib.sha256(b"".join(np.ascontiguousarray(o).tobytes() for o in out)).hexdigest())
"""


class TestCpuHalf(BothRoutes, unittest.TestCase):
    MODULE      = "test_cpu_half"
    ROUTE_CASES = ROUTE_CASES

    def test_schedules_as_float32(self):
        """A CAST ends ranges as any elementwise op does (indexing.py:271 at 365f87a8a): the convolution's
        cotangent is stored, and BLAS computes the gradient.  A weight read as float32 is not copied."""
        counts = {}
        for dt in (dtypes.float32, *HALVES):
            i, k, a, b = (Tensor.ones(*s, dtype=dt).contiguous().realize() for s in ((2, 8, 16, 16), (16, 8, 3, 3), (40, 64), (64, 48)))
            loss = lambda: i.conv2d(k, padding=1).float().square().mean()
            counts[dt] = []
            for f in (lambda: loss().gradient(i)[0], lambda: loss().gradient(k)[0], lambda: a.float() @ b.float(),
                      lambda: a.matmul(b, dtype=dtypes.float32), lambda: a.reshape(1, 40, 64).float().expand(3, 40, 64) @ b.float()):
                t, before = f(), GlobalCounters.kernel_count
                t.realize()
                counts[dt].append(GlobalCounters.kernel_count - before)
        self.assertEqual(counts[dtypes.float32], [3, 3, 1, 1, 1])
        self.assertEqual(len({tuple(c) for c in counts.values()}), 1, counts)

    def test_routes_give_the_same_bits(self):
        outs = [run_child(BITS, 900, DEV="cpu", THVM_CPU_JIT_WARMUP=w, THVM_CPU_BLAS_DISABLE="1") for w in ("0", "1000000000")]
        for o in outs:
            self.assertEqual(o.returncode, 0, o.stderr[-3000:])
            self.assertNotIn("compile failed", o.stderr)
        self.assertEqual(len(outs[0].stdout.splitlines()), len(ROUTE_CASES))
        jit, walked = (o.stdout.splitlines() for o in outs)
        self.assertEqual([a.rsplit(" ", 1)[0] for a, b in zip(jit, walked) if a != b], [])


if __name__ == "__main__":
    unittest.main()
