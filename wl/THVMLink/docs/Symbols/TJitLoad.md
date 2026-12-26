---
Template: Symbol
Name: TJitLoad
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TJitLoad
Keywords: [JIT, load, import, recording, safetensors, deployment]
SeeAlso: [TJitSave, TJit, TRealize]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TJitLoad]()[*file*]</code> gives a closure that replays the recording in *file*, written by [TJitSave]().

## Details & Options

- The closure works as the one that was saved, without the function it was made from: no graph is built and no kernel is scheduled or optimized.
- *file* may also come from the Python function `thvm.engine.jit.jit_save`. The closure then takes the tensor arguments in the order of the recorded call.
- Its arguments are tensors of the recorded shapes and types, and the numbers and strings that the recording was made with, which are built into its kernels.
- A recorded function that changes a tensor with <code>[TSet]()</code> goes on from the values that were saved. The file itself never changes.
- A tensor on the CPU is read from the file where it lies, so the file must stay in place while the closure is in use.
- With the option <code>"Refs" -> <|*name* -> *t*, …|></code> the closure uses the tensors *t* where [TJitSave]() left tensors out of the file.
- The recording is replayed on the device it was saved from.
- `TJitDrop[`*closure*`]` releases the recording. A closure without one cannot record again, so load the file again.

## Basic Examples

A closure that takes the exponential of a scaled input:

```wl
f = TJit[Function[x, TRealize[Exp[2.*x]]]]
```

<!-- => a TJitClosure summary box: captured: no, ops: 0 -->

Record it:

```wl
Normal[f[TTensorCreate[{0., 0.5}]]]
```

<!-- => {1., 2.71828} -->

Save the recording:

```wl
file = TJitSave[f, FileNameJoin[{$TemporaryDirectory, "exp.safetensors"}]]
```

<!-- => the path of exp.safetensors in $TemporaryDirectory -->

Load it as a new closure:

```wl
g = TJitLoad[file]
```

<!-- => a TJitClosure summary box: captured: yes, ops: 1 -->

Apply it:

```wl
Normal[g[TTensorCreate[{0.5, 0.}]]]
```

<!-- => {2.71828, 1.} -->

## Possible Issues

A closure recorded on a vector of two elements:

```wl
f = TJit[Function[x, TRealize[x + 1.]]]
```

<!-- => a TJitClosure summary box: captured: no, ops: 0 -->

Record it:

```wl
Normal[f[TTensorCreate[{1., 2.}]]]
```

<!-- => {2., 3.} -->

Save the recording:

```wl
file = TJitSave[f, FileNameJoin[{$TemporaryDirectory, "shape.safetensors"}]]
```

<!-- => the path of shape.safetensors in $TemporaryDirectory -->

The loaded closure takes no vector of another length:

```wl
TJitLoad[file][TTensorCreate[{1., 2., 3.}]]
```

<!-- => TJit::args message, then a Failure -->
