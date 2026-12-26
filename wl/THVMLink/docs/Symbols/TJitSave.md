---
Template: Symbol
Name: TJitSave
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TJitSave
Keywords: [JIT, save, export, recording, safetensors, deployment]
SeeAlso: [TJitLoad, TJit, TRealize, FileByteCount]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TJitSave]()[*closure*, *file*]</code> writes what the [TJit]() closure *closure* recorded, its kernels and the tensors they read, to *file* and gives *file*.

## Details & Options

- <code>[TJitLoad]()[*file*]</code> gives a closure that replays the recording, in the same session or another one, without the function it was made from. The Python function `thvm.engine.jit.jit_load` reads the file too.
- The closure must have been applied once, so that it holds a recording.
- The file is a `.safetensors` file. It holds the tensors that the kernels read and do not compute, such as weights, and each kernel as an optimized graph. It holds no compiled code.
- A tensor that the recorded function changes with <code>[TSet]()</code> is saved with its present values.
- The result of the function may be a tensor, or lists and associations of tensors.
- With the option <code>"Refs" -> <|*name* -> *t*, …|></code> the tensors *t* stay out of the file, and [TJitLoad]() is given them again by name.
- With the option <code>"Metadata" -> <|*key* -> *value*, …|></code> the strings are added to the header of the file.
- A kernel whose size is a symbolic dimension cannot be saved.

## Basic Examples

A stored matrix:

```wl
w = TRealize[TTensorCreate[{{1., 2.}, {3., 4.}}]]
```

<!-- => a TTensor summary box: shape 2 x 2, dtype f32 -->

A closure that multiplies by it:

```wl
f = TJit[Function[x, TRealize[x . w]]]
```

<!-- => a TJitClosure summary box: captured: no, ops: 0 -->

Its first application records the product:

```wl
Normal[f[TTensorCreate[{{1., 0.}, {0., 1.}}]]]
```

<!-- => {{1., 2.}, {3., 4.}} -->

Save the recording:

```wl
file = TJitSave[f, FileNameJoin[{$TemporaryDirectory, "product.safetensors"}]]
```

<!-- => the path of product.safetensors in $TemporaryDirectory -->

A closure made from the file, which holds the matrix:

```wl
g = TJitLoad[file]
```

<!-- => a TJitClosure summary box: captured: yes, ops: 1 -->

Apply it:

```wl
Normal[g[TTensorCreate[{{1., 1.}, {0., 2.}}]]]
```

<!-- => {{4., 6.}, {6., 8.}} -->

## Options

### "Refs"

A stored vector:

```wl
b = TRealize[TTensorCreate[{10., 20.}]]
```

<!-- => a TTensor summary box: shape 2, dtype f32 -->

A closure that adds it:

```wl
f = TJit[Function[x, TRealize[x + b]]]
```

<!-- => a TJitClosure summary box: captured: no, ops: 0 -->

Record the sum:

```wl
Normal[f[TTensorCreate[{1., 1.}]]]
```

<!-- => {11., 21.} -->

Save the recording without the vector:

```wl
file = TJitSave[f, FileNameJoin[{$TemporaryDirectory, "sum.safetensors"}], "Refs" -> <|"b" -> b|>]
```

<!-- => the path of sum.safetensors in $TemporaryDirectory -->

Give another vector in its place on loading:

```wl
g = TJitLoad[file, "Refs" -> <|"b" -> TTensorCreate[{100., 200.}]|>]
```

<!-- => a TJitClosure summary box: captured: yes, ops: 1 -->

The loaded closure adds that one:

```wl
Normal[g[TTensorCreate[{1., 1.}]]]
```

<!-- => {101., 201.} -->

## Possible Issues

A closure that has not been applied holds no recording to save:

```wl
TJitSave[TJit[Function[x, TRealize[x + 1.]]], FileNameJoin[{$TemporaryDirectory, "none.safetensors"}]]
```

<!-- => TJitSave::none message, then a Failure -->
