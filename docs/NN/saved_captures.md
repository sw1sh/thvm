# A captured function as a file

A captured function (`TinyJit` in Python, `TJit` in the Wolfram Language) can be
written to a file and replayed by another process, which then builds no graph,
schedules nothing and optimizes no kernel. It is tinygrad's `jit_save` and
`jit_load` (`engine/jit.py:183-218` at `3f62a5df`).

```python
from thvm.engine.jit import jit_load, jit_save
f = TinyJit(lambda x: net(x), prune=True)
f(x); f(x)                                  # the second call captures
jit_save(f, "net.safetensors", metadata={"name": "net"})
g = jit_load("net.safetensors")             # in any process, without net
```

```wl
TJitSave[f, "net.safetensors", "Metadata" -> <|"name" -> "net"|>]
g = TJitLoad["net.safetensors"]
```

Each language loads the other's files: the description of the arguments and of
the result (the metadata entry `host`) has one form, which
[py/thvm/_misc.py](../../py/thvm/_misc.py) and
[Jit.wl](../../wl/THVMLink/Kernel/Jit.wl) share.

## What the file holds

It is a `.safetensors` file, written and read by
[src/jit/save.c](../../src/jit/save.c):

- **tensors**: the bytes of every buffer that the capture reads and no kernel
  makes, which are the weights and the state. The buffers in between are only
  sized. On the CPU a weight that no kernel writes is read in place from the
  mapped file; any other is copied, so the file never changes;
- **metadata `jit`**: the capture as text, a record for each buffer, tensor,
  graph node, kernel, dispatch and result (the list is at the top of `save.c`),
  and `checksum`, which finds a damaged text before anything is built from it;
- **metadata `host`**: names, shapes, types and views of the arguments, the
  other arguments' values, and the shape of the result;
- the caller's own metadata.

A kernel is saved as its optimized graph, not as compiled code. A loaded kernel
takes the route it took before (BLAS, compiled, walked). The load compiles all
kernels in one go, or finds that build in the disk cache.

What a load saves is the work before the kernels, not the compiler. For a
transformer of 12 blocks (228 kernels) on 4 CPU cores, the load and its first
call take 433 ms where nothing is compiled yet, against 439 ms for the first call
of the built function. With the compiled code on disk they take 33 ms, against
76 ms for the two calls that a `TinyJit` needs before it replays. Small functions
gain nothing: 11 ms of every load that compiles for the CPU is asking the C
compiler which one it is, once a process.

A tensor named in `refs` (`"Refs"`) stays out of the file, and the load is given
it again by name. That is for weights that several captures share, or that are
on disk already.

## State

A captured function that writes a tensor (an optimizer's step, a cache, a random
counter) goes on from the values of the moment it was saved. The loaded function
has its own copy of that state: neither it nor the original sees the other's
calls. A tensor given as a ref is written in place.

## What it refuses

`JitError` in Python and a `Failure` in the Wolfram Language say why:

- a kernel with a symbolic size, a custom kernel, or an assign at an offset
  that a `Variable` gives;
- a capture that runs on more than one device, or loading on a machine without
  the device it was saved from;
- a result that is no view of a buffer: return its contiguous copy;
- a call with other shapes, types or views than the recorded one, or with other
  numbers or strings, which are built into the kernels;
- a damaged or cut file. The checksum finds damage, not intent, and the indexes
  inside a kernel are not checked, so load only files whose program you would
  run. The bytes of the weights have no checksum.

One function goes into a file, where tinygrad takes a dict of them too.

The tests are [test_jit_save.c](../../tests/test_jit_save.c), which also damages
and cuts a file, [test_jit_save.py](../../py/tests/test_jit_save.py), which also
loads in a fresh process, and [jit_save.wlt](../../wl/THVMLink/Tests/jit_save.wlt).
