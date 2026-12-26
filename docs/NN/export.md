# A net as one C function

`thvm.export_model.export_model(model, "clang", *inputs, model_name="net")`
writes a net's forward pass as one C function, for a program that has no thvm
and no compiler at run time. It is tinygrad's `extra/export_model.py` for its
target `clang`.

```python
from thvm.export_model import export_model
prg, in_bytes, out_bytes, state = export_model(net, "clang", Tensor.zeros(1, 122).contiguous())
open("net.c", "w").write(prg)     # void net(const float *in0, float *out0)
```

The arguments are the inputs in order, then the outputs. The shapes and dtypes
are those of the inputs it was called with.

## How

The model runs twice under a pruned `TinyJit`, as in tinygrad's `jit_model`,
and [src/jit/export.c](../../src/jit/export.c) (`jit_export`) writes what the
capture holds:

- each distinct kernel once, in the C text that the CPU JIT compiles
  (`cpu_jit_render_canon`), so a matmul that BLAS runs inside thvm, whole or a
  slice at a time, is a loop here, and its last digits can differ;
- each buffer that no kernel writes, the weights, as a `static const` array.
  Nine digits give back a float32;
- each buffer in between as an array on the stack. tinygrad makes them
  globals; on the stack the function has no state, and several threads may
  call it;
- the calls, in the order a replay runs them. A buffer that its kernel writes
  only in part is zeroed first, as thvm's new buffers are.

Keep a dense layer's weights as [inputs, outputs] and write `x @ w`: the
kernel then adds one input's row of weights after the other, which the
compilers vectorize. `nn.Linear` holds [outputs, inputs], where each output
is a dot product that they may not reorder: 6 us against 1 for a net of
122-128-64-1 with `gcc -O3`. Pass `w.transpose(0, 1).contiguous().realize()`
to the exported function instead.

gcc and clang compile the text (it uses statement expressions, `__auto_type`
and vector types); it links with `-lm`.
The file asks gcc for `O3`: at `-O2` gcc left the net above at 3.1 us a call,
with the pragma it takes 1.2. clang takes 1.2 at `-O2`.
It may also be included in another source: it restores gcc's options at its
end, gives no warning under `-Wall -Wextra -Wpedantic`, and holds the helpers
of the kernels (`thvm_xexp2f`, `thvm_ipow`, `thvm_threefry`, which `src/thvm.c`
defines too) only where a kernel calls one.

## What it refuses

`export_model` raises a `JitError` that says why, where the net assigns to a
tensor or keeps a value from call to call, gathers a view into a buffer of its
own, runs a kernel without C text (16- and 8-bit floats, custom kernels),
holds a weight that is no float32, int32 or 8-bit integer, or returns a view
of another buffer.
