"""Small tinygrad behaviours of nn and helpers: BatchNorm counts its training
batches (nn/__init__.py:59), a layer's state has tinygrad's names, order, shapes
and dtypes, and fetch(gunzip=True) stores the decompressed body under a .gunzip
name (helpers.py:476-484)."""
import gzip
import os
import tempfile
import unittest

import numpy as np

import helpers
from thvm import Context, Tensor, nn
from thvm.helpers import fetch


class TestNnBookkeeping(unittest.TestCase):
    def test_batchnorm_counts_training_batches(self):
        bn = nn.BatchNorm(3)
        x = Tensor(np.arange(24, dtype=np.float32).reshape(2, 3, 2, 2))
        with Context(TRAINING=1):
            for _ in range(3):
                bn(x).realize()
                Tensor.realize(bn.running_mean, bn.running_var, bn.num_batches_tracked)
        self.assertEqual(bn.num_batches_tracked.numpy().dtype, np.int64)
        self.assertEqual(bn.num_batches_tracked.item(), 3)

    @unittest.skipUnless(helpers.have_tinygrad(), "tinygrad not importable")
    def test_layer_state_is_tinygrads(self):
        import tinygrad.nn as tnn

        def state(lib, make):
            return [(k, v.numpy().shape, v.numpy().dtype) for k, v in lib.state.get_state_dict(make(lib)).items()]
        for name, make in {
            "Linear": lambda m: m.Linear(3, 4),
            "Conv2d": lambda m: m.Conv2d(3, 4, 3),
            "BatchNorm": lambda m: m.BatchNorm(3),
            "BatchNorm without running stats": lambda m: m.BatchNorm(3, track_running_stats=False),
            "LayerNorm": lambda m: m.LayerNorm(3),
            "GroupNorm": lambda m: m.GroupNorm(2, 4),
            "RMSNorm": lambda m: m.RMSNorm(3),
            "Embedding": lambda m: m.Embedding(5, 3),
        }.items():
            with self.subTest(name):
                self.assertEqual(state(nn, make), state(tnn, make))

    def test_fetch_gunzip_decompresses(self):
        body = b"thvm fetch gunzip\n" * 100
        with tempfile.TemporaryDirectory() as d:
            src = os.path.join(d, "blob.gz")
            with open(src, "wb") as f:
                f.write(gzip.compress(body))
            fp = fetch("file://" + src, name=os.path.join(d, "out"), gunzip=True)
            self.assertEqual(fp.read_bytes(), body)


if __name__ == "__main__":
    unittest.main()
