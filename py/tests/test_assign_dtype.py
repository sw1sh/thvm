"""assign() takes a value of self's dtype alone, as tinygrad's (tensor.py:298-299 at 3f62a5df), and the
optimizers cast what they assign (nn/optim.py:128, 167-168, 181).

A pending tensor took a value of another dtype and kept its own label, so its elements were read as
the wrong type; a stored one had the value converted through host memory.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_assign_dtype.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Context, GlobalCounters, Tensor, dtypes
from thvm.optim import LAMB, LARS, SGD, Adam, AdamW, Muon


class TestAssignDtype(unittest.TestCase):
    def test_mismatch_raises_and_changes_nothing(self):
        x = Tensor([1.5, 2.5, 3.5])
        for a in (Tensor.zeros(3, dtype=dtypes.int32), Tensor([0, 0, 0]),
                  Tensor.zeros(6, dtype=dtypes.int32).contiguous().realize()[1:4],
                  Tensor([0, 0, 0]) + 0):
            with self.assertRaisesRegex(RuntimeError, "assign dtype mismatch"):
                a.assign(x)
            np.testing.assert_array_equal(a.numpy(), [0, 0, 0])
            self.assertEqual(a.numpy().dtype, np.int32)

    def test_every_other_dtype_raises(self):
        a = Tensor([0., 0.]).realize()
        for dt in (dtypes.float16, dtypes.float64, dtypes.int32, dtypes.bool):
            with self.assertRaises(RuntimeError):
                a.assign(Tensor([1, 0]).cast(dt))

    def test_in_place_op_that_changes_the_dtype_raises(self):
        a = Tensor([1, 2]).realize()
        with self.assertRaises(RuntimeError):
            a += 0.5
        with self.assertRaises(RuntimeError):
            a /= 2
        np.testing.assert_array_equal(a.numpy(), [1, 2])

    def test_a_python_number_takes_the_dtype(self):
        for five in (5, Tensor(5)):
            for dt in (dtypes.float32, dtypes.float16, dtypes.uint8, dtypes.int64):
                a = Tensor([0, 0]).cast(dt).contiguous().realize()
                np.testing.assert_array_equal(a.assign(five).numpy(), [5, 5])
                self.assertEqual(a.dtype, dt)
        h = Tensor([0., 0.]).half().realize()
        np.testing.assert_array_equal(h.assign(Tensor(1.5)).numpy(), [1.5, 1.5])
        i, b = Tensor([0, 0]).realize(), Tensor([False, False]).realize()
        for a, x in ((i, Tensor(1.5)), (b, Tensor(5)), (h, Tensor(True)), (h, Tensor(5, dtype=dtypes.int32))):
            with self.assertRaises(RuntimeError):
                a.assign(x)
        np.testing.assert_array_equal(i.assign([1, 2]).numpy(), [1, 2])


OPTIMIZERS = {
    "sgd":      lambda ps: SGD(ps, lr=0.1),
    "momentum": lambda ps: SGD(ps, lr=0.1, momentum=0.9, weight_decay=0.01, nesterov=True),
    "adam":     lambda ps: Adam(ps, lr=0.01),
    "adamw":    lambda ps: AdamW(ps, lr=0.01),
    "lamb":     lambda ps: LAMB(ps, lr=0.01, weight_decay=0.01),
    "lars":     lambda ps: LARS(ps, lr=0.1),
    "muon":     lambda ps: Muon(ps, lr=0.01),
}


class TestOptimizerDtype(unittest.TestCase):
    def steps(self, make, dt):
        """(the weights after three steps, the kernels of the last step)"""
        rng = np.random.default_rng(0)
        w = Tensor(rng.normal(size=(6, 4)).astype(np.float32)).cast(dt).realize()
        x = Tensor(rng.normal(size=(5, 6)).astype(np.float32)).realize()
        opt = make([w])
        for _ in range(3):
            opt.zero_grad()
            (x @ w.float()).square().mean().backward()
            w.grad.realize()   # its cast to dt is a kernel of its own
            GlobalCounters.reset()
            opt.step()
            kernels = GlobalCounters.kernel_count
        self.assertEqual(w.dtype, dt)
        return w.float().numpy(), kernels

    def test_weights_keep_their_dtype(self):
        with Context(TRAINING=1):
            for name, make in OPTIMIZERS.items():
                want, kernels = self.steps(make, dtypes.float32)
                for dt, tol in ((dtypes.float16, 4e-3), (dtypes.bfloat16, 3e-2), (dtypes.float64, 1e-5)):
                    with self.subTest(optimizer=name, dtype=dt):
                        got, n = self.steps(make, dt)
                        np.testing.assert_allclose(got, want, atol=tol)
                        self.assertEqual(n, kernels)

    def test_moments_are_float32_under_a_half_default(self):
        """v, 0.001 times a squared gradient, is 0 in fp16 for a small one, which leaves Adam eps to divide by."""
        with Context(TRAINING=1):
            for name, make in OPTIMIZERS.items():
                want, kernels = self.steps(make, dtypes.float32)
                for dt, tol in ((dtypes.float16, 4e-3), (dtypes.bfloat16, 3e-2)):
                    with self.subTest(optimizer=name, dtype=dt):
                        dtypes.default_float = dt
                        try:
                            got, n = self.steps(make, dt)
                            opt = make([Tensor([1.0, 2.0])])
                        finally:
                            dtypes.default_float = dtypes.float32
                        np.testing.assert_allclose(got, want, atol=tol)
                        self.assertEqual(n, kernels)
                        moments = [m for a in ("b", "m", "v") for m in getattr(opt, a, [])]
                        self.assertEqual({m.dtype for m in moments}, set() if name == "sgd" else {dtypes.float32})


if __name__ == "__main__":
    unittest.main()
