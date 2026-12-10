"""A bitcast between itemsizes rescales the last axis (tinygrad uop/ops.py:392-397), lowered as
tinygrad's expand_bitcast (schedule/prepare.py:153-162); cases from tinygrad
test/runtime/test_dtype.py TestBitCast and test/runtime/test_assign.py."""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor, dtypes


class TestBitcastSizes(unittest.TestCase):
    def test_widen(self):
        a = Tensor([72, -90, 27, 40, -53, 70, 96, 51], dtype=dtypes.int8).bitcast(dtypes.short)
        self.assertEqual(a.shape, (4,))
        self.assertEqual(a.tolist(), [-22968, 10267, 18123, 13152])

    def test_narrow(self):
        a = Tensor([0x0201, 0x0403], dtype=dtypes.uint16).bitcast(dtypes.uint8)
        self.assertEqual(a.shape, (4,))
        self.assertEqual(a.tolist(), [1, 2, 3, 4])

    def test_subword_slice(self):
        for dtype, values in ((dtypes.uint16, [0x0201, 0x0403, 0x0605, 0x0807]),
                              (dtypes.uint32, [0x04030201, 0x08070605])):
            a = Tensor(values, dtype=dtype).realize()
            for start, end in ((0, 1), (1, 3), (2, 3), (1, 5), (2, 6), (0, 8)):
                with self.subTest(dtype=dtype, start=start, end=end):
                    out = a.bitcast(dtypes.uint8)[start:end].contiguous()
                    self.assertEqual(out.shape, (end - start,))
                    self.assertEqual(out.tolist(), list(range(1, 9))[start:end])

    def test_subword_slice_bitcast(self):
        a = Tensor([0x04030201, 0x08070605], dtype=dtypes.uint32).realize()
        self.assertEqual(a.bitcast(dtypes.uint8)[1:3].bitcast(dtypes.uint16).contiguous().tolist(), [0x0302])

    def test_shape_change(self):
        rng = np.random.default_rng(0)
        for np1, dt1, np2, dt2 in ((np.uint8, dtypes.uint8, np.int64, dtypes.int64),
                                   (np.int64, dtypes.int64, np.uint8, dtypes.uint8)):
            n = 32 if np1 is np.uint8 else 4
            data = rng.integers(0, 255 if np1 is np.uint8 else 2**40, size=n, dtype=np1).reshape(2, 2, -1)
            out = Tensor(data, dtype=dt1).bitcast(dt2)
            want = data.view(np2)
            self.assertEqual(out.shape, want.shape)
            np.testing.assert_equal(out.numpy(), want)

    def test_float_bits(self):
        a = Tensor([1.0, -2.0], dtype=dtypes.float32).bitcast(dtypes.uint16)
        np.testing.assert_equal(a.numpy(), np.array([1.0, -2.0], dtype=np.float32).view(np.uint16))

    def test_unsupported_size(self):
        with self.assertRaises(RuntimeError):
            Tensor([1, 2, 3], dtype=dtypes.uint8).bitcast(dtypes.uint16)

    def test_assign_into_a_widening_view(self):
        a = Tensor([0] * 8, dtype=dtypes.uint8).realize()
        a.bitcast(dtypes.int64).assign(Tensor([12345], dtype=dtypes.int64)).realize()
        np.testing.assert_equal(a.numpy(), [57, 48, 0, 0, 0, 0, 0, 0])


if __name__ == "__main__":
    unittest.main()
