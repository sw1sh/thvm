"""The learned clause order's net as C (docs/ATP/clause_net.md).

    make py && DEV=cpu PYTHONPATH=py python tools/atp_enigma/clause_net.py NET.pnf src/fol/pri_net_forward.c

thvm writes the forward pass of NET.pnf as `void cnf_net(const float *in0, float *out0)`: the
numbers of one clause in, its value out.  The prover includes the file.

NET.pnf is what a training run saves, little endian: "PNF1", the inputs m, the layers l, their
l + 1 widths from m to 1, the number each input reads, the inputs' means and inverse deviations,
then each layer's weights [inputs, outputs] and its biases."""
import sys

import numpy as np

from thvm import Tensor
from thvm.export_model import export_model

RAW = 122   # the numbers of a clause (cnf_px_all in src/fol/pri_net_more.c)


def read(path):
    """The means, the inverse deviations and the layers (weights, biases) of a net file."""
    data = open(path, "rb").read()
    if data[:4] != b"PNF1":
        raise ValueError(f"{path}: not a net of dense layers")
    m, l = np.frombuffer(data, "<u4", 2, 4)
    widths = np.frombuffer(data, "<u4", l + 1, 12)
    at = 12 + 4 * (int(l) + 1)
    if m != RAW or list(np.frombuffer(data, "<u4", m, at)) != list(range(RAW)):
        raise ValueError(f"{path}: the net must read all {RAW} numbers in order")
    at += 4 * RAW

    def take(*shape):
        nonlocal at
        a = np.frombuffer(data, "<f4", int(np.prod(shape)), at).reshape(shape)
        at += a.nbytes
        return a

    mean, istd = take(RAW), take(RAW)
    layers = [(take(i, o), take(o)) for i, o in zip(widths.tolist(), widths.tolist()[1:])]
    if at != len(data):
        raise ValueError(f"{path}: {len(data) - at} bytes left over")
    return mean, istd, layers


class ClauseNet:
    def __init__(self, path):
        mean, istd, layers = read(path)
        self.mean, self.istd = Tensor(mean).realize(), Tensor(istd).realize()
        self.layers = [(Tensor(w).realize(), Tensor(b).realize()) for w, b in layers]

    def __call__(self, x):
        x = (x - self.mean) * self.istd
        for i, (w, b) in enumerate(self.layers):
            x = x @ w + b
            if i + 1 < len(self.layers):
                x = x.relu()
        return x


if __name__ == "__main__":
    net, out = sys.argv[1:]
    text = export_model(ClauseNet(net), "clang", Tensor.zeros(1, RAW).contiguous().realize(), model_name="cnf_net")[0]
    with open(out, "w") as f:
        f.write(text)
