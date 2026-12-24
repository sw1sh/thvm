"""Tensor.rand is tinygrad's threefry2x32 (uop/decompositions.py:308-320, mixin/rand.py): the bits and
the seeded draw equal tinygrad's jax-generated references (test/unit/test_randomness.py
test_threefry_against_reference and _full), on both CPU routes, where a uint32 counter word wraps before it
widens; a 16-bit float draw stays in [0, 1)
(its kernels are the walker's, as for any narrow-float CAST).

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_threefry.py -q
"""
import unittest

import numpy as np

import helpers
from thvm import Device, Tensor, dtypes, nn

BITS = [2221762175, 1752107825, 653745012, 1967534793, 1395205442, 3840423848, 2159346757, 603508235,
        3319473678, 3363866483, 3544324138, 1436466838, 2169858556, 2570072943, 2387150698, 3678370550,
        2911697663, 403244401, 2560861638, 1692360114]
RAND = [0.45735931396484375, 0.6311527490615845, 0.15571284294128418, 0.8149417638778687, 0.7862188816070557,
        0.8008807897567749, 0.568588376045227, 0.9852620363235474, 0.42314577102661133, 0.9811755418777466]


def case_bits():
    counts0, counts1 = Tensor.arange(20, dtype=dtypes.uint32).chunk(2)
    r = Tensor._threefry_random_bits(Tensor([0, 1337], dtype=dtypes.uint32), counts0, counts1).numpy()
    np.testing.assert_array_equal(r, np.array(BITS, np.uint32))


def case_counter_word_wraps():
    # rand's counter combine: a uint32 sum past 2^32 wraps before it widens, as the C kernels compute it;
    # the walker kept the carry, which landed in the high word.
    x = Tensor([0xFFFFFFFF, 0xFFFFFFFE, 7], dtype=dtypes.uint32).realize()
    w = ((x + 4).cast(dtypes.uint64) << 32) | (x + 2).cast(dtypes.uint64)
    np.testing.assert_array_equal(w.numpy(), np.array([(3 << 32) | 1, (2 << 32) | 0, (11 << 32) | 9], np.uint64))


def case_wrapped_sum_is_read():
    # rand's carry is (low + n) < low: a comparison, a conversion and a condition read the wrapped sum too.
    a = np.array([0xFFFFFFFF, 0xFFFFFFFC, 7], np.uint32)
    x = Tensor(a, dtype=dtypes.uint32).realize()
    s = a + np.uint32(4)
    np.testing.assert_array_equal((x + 4 < x).numpy(), s < a)
    np.testing.assert_array_equal((x + 4 == 0).numpy(), s == 0)
    np.testing.assert_array_equal((x + 4).cast(dtypes.float32).numpy(), s.astype(np.float32))
    np.testing.assert_array_equal((x + 4).cast(dtypes.bool).where(1, 2).numpy(), np.where(s != 0, 1, 2))


def case_seeded_rand():
    Tensor.manual_seed(1337)
    np.testing.assert_allclose(Tensor.rand(20).numpy()[:10], RAND, atol=1e-5, rtol=1e-5)


def case_seeded_randn():
    # tinygrad's values: the sum of the two halves of a draw is a uint32 even where one is padding, whose
    # element has no dtype, so the shift of a word past 2^31 keeps no sign.
    Tensor.manual_seed(1)
    np.testing.assert_allclose(Tensor.randn(6).numpy(), [-0.25562, -0.37939, 1.71935, 0.08412, -0.42595, 0.20496], atol=1e-5)


def case_piece_of_a_cat():
    # Each piece of a cat is a computed uint32 plus the other pieces' padding.
    a = np.array([0xF0000001, 7, 0x80000000], np.uint32)
    x = Tensor(a, dtype=dtypes.uint32).realize()
    pieces = [x ^ k for k in range(1, 5)]
    whole = pieces[0].cat(*pieces[1:])
    for k in range(4):
        np.testing.assert_array_equal((whole[3 * k:3 * k + 3] >> 9).numpy(), (a ^ np.uint32(k + 1)) >> 9, str(k))


def case_counter_overflow():
    # tinygrad's test_random_counter_overflow
    Tensor.manual_seed(1337)
    Tensor.rand(1).realize()
    counter = Tensor._device_rng_counters[Device.DEFAULT]
    counter.assign(Tensor([0xFFFFFFFF - 5, 0], dtype=dtypes.uint32)).realize()
    for want in ([4, 1], [14, 1]):
        Tensor.rand(10).realize()
        np.testing.assert_array_equal(counter.numpy(), want)


ROUTE_CASES = [(n[5:], f) for n, f in sorted(globals().items()) if n.startswith("case_")]


class TestBothRoutes(helpers.BothRoutes, unittest.TestCase):
    MODULE = "test_threefry"
    ROUTE_CASES = ROUTE_CASES


class TestLazyDraws(unittest.TestCase):
    """Draws built before any is realized have the values of draws realized one by one."""

    def draws(self):
        Tensor.manual_seed(3)
        return [Tensor.rand(5), Tensor.randn(4), Tensor.uniform(3, 2, low=-1, high=1), Tensor.rand(5)]

    def setUp(self):
        Tensor.manual_seed(3)
        self.want = [f().numpy() for f in (lambda: Tensor.rand(5), lambda: Tensor.randn(4),
                                           lambda: Tensor.uniform(3, 2, low=-1, high=1), lambda: Tensor.rand(5))]
        self.assertFalse(np.array_equal(self.want[0], self.want[3]))

    def test_any_order(self):
        for order in ([0, 1, 2, 3], [3, 2, 1, 0], [2, 0, 3, 1]):
            ts = self.draws()
            for i in order:
                np.testing.assert_array_equal(ts[i].numpy(), self.want[i], f"{order} {i}")

    def test_together(self):
        ts = self.draws()
        Tensor.realize(*ts)
        for t, w in zip(ts, self.want):
            np.testing.assert_array_equal(t.numpy(), w)

    def test_one_expression(self):
        a, _, _, b = self.draws()
        np.testing.assert_allclose((a + 10 * b).numpy(), self.want[0] + 10 * self.want[3], rtol=1e-6)

    def test_layers_start_apart(self):
        # tinygrad's first weights after manual_seed(1)
        Tensor.manual_seed(1)
        l = nn.Linear(4, 3)
        np.testing.assert_allclose(l.weight.numpy().flatten()[:4], [-0.096027, 0.171317, 0.39352, 0.259705], atol=1e-5)
        np.testing.assert_allclose(l.bias.numpy(), [-0.174416, -0.405856, -0.025407], atol=1e-5)
        a, b = nn.Linear(8, 8), nn.Linear(8, 8)
        self.assertFalse(np.array_equal(a.weight.numpy(), b.weight.numpy()))


class TestNarrowRand(unittest.TestCase):
    def test_stays_below_one(self):
        Tensor.manual_seed(0)
        for dt in (dtypes.float16, dtypes.bfloat16, dtypes.float64):
            x = Tensor.rand(2, 64, 64, dtype=dt).float().numpy()
            self.assertTrue(x.min() >= 0 and x.max() < 1, dt)
            self.assertGreater(len(np.unique(x)), min(1000, 2 ** dtypes.finfo(dt)[1] // 4), dt)


if __name__ == "__main__":
    unittest.main()
