"""A net as one C function: tinygrad's extra/export_model.py for clang.

The function is `void net(const float *in0, .., float *out0, ..)`, the inputs then the outputs.
It holds the weights as constants and the buffers in between on the stack, so it has no state,
and it needs no thvm, BLAS or malloc.  gcc and clang compile it."""
from __future__ import annotations

import math
import os
import tempfile

from ._misc import JitError, TinyJit
from .nn_state import get_state_dict


def export_model(model, target: str, *inputs, model_name: str = "net"):
    """(the C text, {input name: bytes}, {output name: bytes}, the model's state) of `model` called
    on `inputs`, whose shapes and dtypes are fixed in it."""
    from .tensor import _TH, Tensor
    if target != "clang":
        raise NotImplementedError(f"export_model writes C only (target 'clang'), not {target!r}")
    if not model_name.isidentifier():
        raise ValueError(f"{model_name!r} is no C name")
    forward = getattr(model, "forward", model)

    # What does not depend on the inputs runs here, once (prune).
    @TinyJit(prune=True)
    def run(*x):
        out = forward(*x)
        return [out] if isinstance(out, Tensor) else list(out)
    for _ in range(2):
        outs = run(*inputs)

    if not all(_TH.ten_is_base(o.term) for o in outs):
        raise JitError("export_model: an output is a view of another buffer; use .contiguous()")
    ids = [_TH.ten_get_buf_id(o.term) for o in outs]
    fd, path = tempfile.mkstemp(suffix=".c")
    os.close(fd)
    try:
        if why := _TH.jit_export(run.captured.slot, ids, model_name, path):
            raise JitError(f"export_model: {why}")
        with open(path) as f:
            prg = f.read()
    finally:
        os.unlink(path)
    sizes = [{f"{kind}{i}": math.prod(t.shape) * t.dtype.itemsize for i, t in enumerate(ts)}
             for kind, ts in (("in", inputs), ("out", outs))]
    return prg, *sizes, get_state_dict(model)
