"""Lazy graphs past 2**31 elements index exactly, as tinygrad's do: an extent, a slice start or a stride
past int32 is a literal (the kvar marker sits at the top of the u32 range, src/thvm.h KVAR_BASE), and the
index builders make an int64 constant of an offset past int32 (uop_index_const), which the renderer widens
the address over.  Each graph is lazy, so no buffer of 2**31 elements is allocated.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_index_wide.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor, dtypes

ROWS = 2**19 + 1  # ROWS * 4096 passes 2**31


def wide_ramp():
    """arange(4096) repeated ROWS times, flat: 2**31 + 4096 elements, element k is k % 4096."""
    return Tensor.arange(4096, dtype=dtypes.int32).reshape(1, 4096).expand(ROWS, 4096).reshape(-1)


class TestIndexWide(unittest.TestCase):
    def test_slice_past_2_31(self):
        got = wide_ramp()[2**31 + 5:2**31 + 21].numpy()
        np.testing.assert_array_equal(got, (5 + np.arange(16)) % 4096)

    def test_stride_past_2_31(self):
        got = wide_ramp()[::2**20 + 3][2040:2048].numpy()
        np.testing.assert_array_equal(got, ((2040 + np.arange(8)) * (2**20 + 3)) % 4096)

    def test_arange_tail(self):
        # 2**31 + 16 counts take 65537 blocks of 2**15, a block count past one ramp (src/nn/arange.c).
        got = Tensor.arange(2**31 + 16, dtype=dtypes.int64)[-16:].numpy()
        np.testing.assert_array_equal(got, 2**31 + np.arange(16, dtype=np.int64))

    def test_cumsum_of_2_22(self):
        # Its 256-wide chunk windows unfold to about 512 * 2**22 = 2**31 elements, within u32 dims.
        got = Tensor.ones(2**22, dtype=dtypes.int32).cumsum()[-3:].numpy()
        np.testing.assert_array_equal(got, [2**22 - 2, 2**22 - 1, 2**22])

    def test_shape_past_kvar_base_raises(self):
        # Shapes of 2**32 - 2**28 elements or more, which C dims cannot hold, raise instead of wrapping:
        # a window of 46341 over 92681 and a cumsum of 2**24 (its chunk windows) unfold to about 2**33.
        with self.assertRaises(ValueError):
            Tensor.ones(46341)._cumalu(0, "sum")
        with self.assertRaises(ValueError):
            Tensor.ones(2**24, dtype=dtypes.int32).cumsum()
        with self.assertRaises(ValueError):
            Tensor.ones(2**16).reshape(1, 2**16).expand(2**16, 2**16)

    def test_sum_of_expand(self):
        got = Tensor.ones(1, dtype=dtypes.float32).expand(2**31 + 16).sum().numpy()
        self.assertEqual(float(got), float(np.float32(2**31 + 16)))


if __name__ == "__main__":
    unittest.main()
