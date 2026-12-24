"""TinyJit with several returned tensors refills every one on replay.

The capture's liveness pass (jit_capture_finalize) replays only the
dispatches its declared result roots need; TinyJit used to declare the
first returned tensor alone, so a replay left the others stale.

On Metal a replay runs the pipelines its recorded commands name, which the
command buffer does not keep alive: the backend must, however many kernels the
process compiled before.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_jit_multi_output.py -q
"""
import os
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor, TinyJit


class TestJitMultiOutput(unittest.TestCase):
    def check_replays(self, n):
        @TinyJit
        def f(x):
            return x * 2, x + 1

        # Call 0 warms up, call 1 captures, calls 2-4 replay.
        for i in range(5):
            x = Tensor(np.full(n, float(i), np.float32)).realize()
            a, b = f(x)
            np.testing.assert_array_equal(a.numpy(), np.full(n, 2.0 * i, np.float32))
            np.testing.assert_array_equal(b.numpy(), np.full(n, i + 1.0, np.float32))

    def test_every_output_refreshes_on_replay(self):
        self.check_replays(4)

    @unittest.skipUnless(os.environ.get("DEV") == "metal", "Metal pipelines")
    def test_replay_after_300_kernels(self):
        for n in range(300):  # one kernel per length
            Tensor(np.zeros(n + 1, np.float32)).realize().add(0.5).realize()
        self.check_replays(5)


if __name__ == "__main__":
    unittest.main()
