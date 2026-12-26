"""Reading a tensor's value leaves its graph, and so its gradient, in place.

tinygrad's numpy() realizes a contiguous() of the tensor (tensor.py:276-285), which no other
tensor reads: the tensor stays the expression it was, and backward() still reaches what it was
computed from.  Only realize() makes it a buffer.  When tinygrad is importable each case must
agree with it.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_read_keeps_graph.py -q
"""
import tempfile
import unittest

import numpy as np

from thvm import Tensor
from thvm.nn.state import safe_save

try:
    from tinygrad import Tensor as TgTensor
except ImportError:
    TgTensor = None

READS = {
    "nothing": lambda h: None,
    "numpy": lambda h: h.numpy(),
    "numpy twice": lambda h: (h.numpy(), h.numpy()),
    "tolist": lambda h: h.tolist(),
    "item of its sum": lambda h: h.sum().item(),
    "numpy of a view": lambda h: h.reshape(2, 2).permute(1, 0).numpy(),
}


def _grad(cls, read):
    w = cls(np.arange(1, 5, dtype=np.float32)).realize()
    h = (w * 3).exp2()
    read(h)
    (h * w).sum().backward()
    return None if w.grad is None else w.grad.numpy()


class TestReadKeepsGraph(unittest.TestCase):
    def test_gradient_below_a_read_value(self):
        want = _grad(Tensor, READS["nothing"])
        for name, read in READS.items():
            with self.subTest(read=name):
                got = _grad(Tensor, read)
                self.assertIsNotNone(got)
                np.testing.assert_array_equal(got, want)

    def test_gradient_below_a_saved_value(self):
        with tempfile.TemporaryDirectory() as d:
            got = _grad(Tensor, lambda h: safe_save({"h": h}, f"{d}/h.safetensors"))
        self.assertIsNotNone(got)
        np.testing.assert_array_equal(got, _grad(Tensor, READS["nothing"]))

    def test_a_read_loss_still_trains(self):
        w = Tensor(np.array([2.0, -1.0], np.float32)).realize()
        loss = (w * w).sum()
        self.assertEqual(loss.item(), 5.0)
        loss.backward()
        np.testing.assert_array_equal(w.grad.numpy(), [4.0, -2.0])

    @unittest.skipIf(TgTensor is None, "tinygrad not importable")
    def test_against_tinygrad(self):
        for name, read in READS.items():
            with self.subTest(read=name):
                np.testing.assert_allclose(_grad(Tensor, read), _grad(TgTensor, read), rtol=1e-6)


if __name__ == "__main__":
    unittest.main()
