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

    def test_sum_of_expand(self):
        got = Tensor.ones(1, dtype=dtypes.float32).expand(2**31 + 16).sum().numpy()
        self.assertEqual(float(got), float(np.float32(2**31 + 16)))


if __name__ == "__main__":
    unittest.main()
