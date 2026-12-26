"""export_model writes a net as one C function that gives the tensors' values.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_export_model.py -q
"""
import ctypes
import os
import shutil
import subprocess
import tempfile
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Device, Tensor, nn
from thvm._misc import JitError
from thvm.export_model import export_model

CCS = [cc for cc in ("clang", "gcc") if shutil.which(cc)]


def compiled(prg, cc, *flags):
    """The library of the C text, compiled with every warning an error."""
    d = tempfile.mkdtemp()
    src, lib = os.path.join(d, "net.c"), os.path.join(d, "net.so")
    with open(src, "w") as f:
        f.write(prg)
    subprocess.run([cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-shared", "-fPIC", *flags, src, "-o", lib, "-lm"],
                   check=True, capture_output=True, text=True)
    return ctypes.CDLL(lib), lib


def call(lib, name, ins, out_shapes):
    outs = [np.full(s, np.nan, np.float32) for s in out_shapes]
    getattr(lib, name)(*[a.ctypes.data_as(ctypes.c_void_p) for a in list(ins) + outs])
    return outs


class Net:
    def __init__(self):
        self.l1, self.l2, self.l3 = nn.Linear(122, 128), nn.Linear(128, 64), nn.Linear(64, 1)

    def __call__(self, x):
        return self.l3(self.l2(self.l1(x).relu()).relu())


@unittest.skipUnless(CCS and Device.DEFAULT == "CPU", "needs a C compiler and the CPU")
class TestExportModel(unittest.TestCase):
    def check(self, model, *arrays, name="net"):
        ins = [Tensor(a).realize() for a in arrays]
        want = model(*ins)
        want = [t.numpy() for t in (want if isinstance(want, (list, tuple)) else [want])]
        prg, in_sizes, out_sizes, state = export_model(model, "clang", *ins, model_name=name)
        self.assertEqual(list(in_sizes.values()), [a.nbytes for a in arrays])
        self.assertEqual(list(out_sizes.values()), [w.nbytes for w in want])
        for cc in CCS:
            lib, path = compiled(prg, cc)
            for _ in range(2):                       # a second call finds no state of the first
                for got, w in zip(call(lib, name, arrays, [w.shape for w in want]), want):
                    np.testing.assert_allclose(got, w, rtol=2e-5, atol=1e-6, err_msg=cc)
        return prg, path, state

    def test_dense_net(self):
        Tensor.manual_seed(3)
        x = np.random.default_rng(0).standard_normal((1, 122)).astype(np.float32)
        prg, path, state = self.check(Net(), x, name="cnf_net")
        self.assertEqual(len(state), 6)
        # Nor does it name a helper of the kernels, which src/thvm.c defines too.
        for word in ("malloc", "cblas", "thvm.h", "thvm_xexp2f", "thvm_ipow", "thvm_threefry"):
            self.assertNotIn(word, prg)
        # No writable data: the function has no state.
        syms = subprocess.run(["nm", path], capture_output=True, text=True).stdout.split("\n")
        self.assertEqual([s for s in syms if "cnf_net" in s and s.split()[-2] in "bBdD"], [])

    def test_a_batch_and_other_inputs(self):
        """Other inputs than those it was captured on."""
        net = Net()
        r = np.random.default_rng(1)
        prg, *_ = export_model(net, "clang", Tensor(r.standard_normal((4, 122)).astype(np.float32)).realize())
        lib, _ = compiled(prg, CCS[0])
        for _ in range(3):
            x = r.standard_normal((4, 122)).astype(np.float32)
            np.testing.assert_allclose(call(lib, "net", [x], [(4, 1)])[0], net(Tensor(x)).numpy(), rtol=2e-5, atol=1e-6)

    def test_two_inputs_two_outputs(self):
        w = Tensor(np.arange(12, dtype=np.float32).reshape(3, 4)).realize()
        r = np.random.default_rng(2)
        self.check(lambda a, b: [(a @ w).exp().sum(0), (b * 2 - a).max(1)],
                   r.standard_normal((5, 3)).astype(np.float32), r.standard_normal((5, 3)).astype(np.float32))

    def test_convolution(self):
        Tensor.manual_seed(4)
        conv, r = nn.Conv2d(2, 3, 3, padding=1), np.random.default_rng(3)
        self.check(lambda x: conv(x).relu().max_pool2d(), r.standard_normal((1, 2, 8, 8)).astype(np.float32))

    def test_gather_by_index(self):
        table = Tensor(np.random.default_rng(5).standard_normal((9, 4)).astype(np.float32)).realize()
        self.check(lambda i: table[i].sum(0), np.array([1, 7, 7, 0], np.int32))

    def test_scatter_sum(self):
        """A small net's outputs for a fixed number of symbols, summed by the role of each."""
        r = np.random.default_rng(6)
        w = Tensor(r.standard_normal((21, 16)).astype(np.float32)).realize()

        def by_role(x, role):
            out = (x @ w).relu()
            return Tensor.zeros(4, 16).scatter_reduce(0, role.reshape(12, 1).expand(12, 16), out, "sum")
        self.check(by_role, r.standard_normal((12, 21)).astype(np.float32),
                   np.array([0, 3, 3, 1, 0, 0, 3, 1, 0, 3, 3, 0], np.int32))

    def test_state_is_refused(self):
        n = Tensor.zeros(3).contiguous().realize()

        def count(x):
            n.assign(n + x)
            return n * 2
        with self.assertRaises(JitError):
            export_model(count, "clang", Tensor(np.ones(3, np.float32)).realize())

    def test_other_targets_are_refused(self):
        with self.assertRaises(NotImplementedError):
            export_model(lambda x: x + 1, "webgpu", Tensor([1.0]))


if __name__ == "__main__":
    unittest.main()
