---
Template: Symbol
Name: TIndexCertificate
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TIndexCertificate
Keywords: [certificate, index arithmetic, simplifier, rewrite, proof, verification, kernel]
SeeAlso: [TRealize, TKernel, TKernelSource, TFindProof]
RelatedGuides: [THVMLink]
RelatedTutorials: [FormalKernels]
---

## Usage

<code>[TIndexCertificate]()[*expr*]</code> realizes *expr* and gives the certificate of the index simplifier: every rewrite of index arithmetic it made while scheduling *expr* into kernels, each with the rule that justifies it.

<code>[TIndexCertificate]()[*expr*, "Rewrites"]</code> gives the rewrites as a list <code>{*rule* -> (*before* -> *after*), ...}</code>, the index expressions written in C.

<!-- #| annotation: 26.12.10: The certificate is recorded by src/uop/cert.c: uop_int_binary and uop_iwhere keep each rewrite the simplifier (src/uop/index_simplify.c) makes while uop_cert_begin has it on, with the rule ID a return names through uop_rule. thvm_wl_uop_cert_end writes the steps with uop_cert_write, the format tests/atp/probe_uop_cert.c writes and tests/atp/uop_rules/UOpCertificate.wl replays in TypeTheory. -->

## Details & Options

- The certificate is an [Association]() with two keys. `"Nodes"` lists the index expressions the steps name, each as <code>{*id*, *op*, *operands*...}</code> with its operands given by id, children before parents: `"IADD"`, `"ISUB"`, `"IMUL"`, `"IDIV"`, `"IMOD"`, `"ILT"`, `"IAND"`, `"IOR"`, `"IXOR"`, `"ISHR"` and `"ISHL"` for C's integer operators, `"IWHERE"` for a selection, <code>{*id*, "CONST", *value*}</code> for a constant and <code>{*id*, "RANGE", *axis*, *extent*}</code> for a loop variable. `"Steps"` lists the rewrites, each as <code>{*rule*, *op*, *operands*..., *result*}</code>: the operation asked for, the node the simplifier gave instead, and the rule.
- A rule is named by its ID in the corpus of index rules that thvm proves, such as `"th.affinediv"`: in C's integer division, `(c * x + y) / c` is `x` when $c > 0$, $x \ge 0$ and $0 \le y < c$. A rewrite whose code names no rule has the rule [None]().
- `"IDIV"` and `"IMOD"` are C's truncating division and remainder, which the kernels compile to.
- In `"Rewrites"`, the loop variable of axis *k* is written `a`*k*, the name [TKernelSource]() gives it.
- A step is listed once, however often the simplifier made it.
- Only the scheduling that *expr* starts is recorded: kernels scheduled before, and kernels whose index arithmetic needs no rewriting, contribute no steps.

## Basic Examples

A vector of 32 numbers:

```wl
x = TTensorCreate[Range[1., 32.]]
```

<!-- => a TTensor summary box: shape 32, dtype f32 -->

The rewrites the simplifier makes to schedule the transpose of the vector read as a 4 by 8 matrix, flattened back to a vector:

```wl
TIndexCertificate[ArrayReshape[Transpose[ArrayReshape[x, {4, 8}]], {32}], "Rewrites"]
```

<!-- => {"th.mul1" -> ("a0 * 1" -> "a0"), "th.recomb1" -> ("((a0 / 4) * 4) + (a0 % 4)" -> "a0"), "th.affinediv" -> ("((a0 * 4) + a1) / 4" -> "a0"), "th.affinemod" -> ("((a0 * 4) + a1) % 4" -> "a1")} -->

## Scope

A vector to transpose as a matrix:

```wl
x = TTensorCreate[Range[1., 32.]]
```

<!-- => a TTensor summary box: shape 32, dtype f32 -->

The certificate itself, with the nodes the steps name by id:

```wl
cert = TIndexCertificate[2 * ArrayReshape[Transpose[ArrayReshape[x, {4, 8}]], {32}]];
```

The third step divides node 10 by node 3 and gives node 7, by the rule `"th.affinediv"`:

```wl
cert["Steps"][[3]]
```

<!-- => {"th.affinediv", "IDIV", 10, 3, 7} -->

Node 10 is the sum of nodes 8 and 9:

```wl
cert["Nodes"][[10]]
```

<!-- => {10, "IADD", 8, 9} -->

Node 7 is the loop variable of axis 0, which runs over 8 values:

```wl
cert["Nodes"][[7]]
```

<!-- => {7, "RANGE", 0, 8} -->

## Properties and Relations

A vector to transpose as a matrix:

```wl
x = TTensorCreate[Range[1., 32.]]
```

<!-- => a TTensor summary box: shape 32, dtype f32 -->

One of the simplifier's rewrites when the transpose is scheduled removes a division:

```wl
TIndexCertificate[3 * ArrayReshape[Transpose[ArrayReshape[x, {4, 8}]], {32}], "Rewrites"][[3]]
```

<!-- => "th.affinediv" -> ("((a0 * 4) + a1) / 4" -> "a0") -->

The kernel's C source reads the input with no division left. The scheduler made the four values of `a1` the lanes of one vector, so the source reads at `a0 + 8 * j` for each lane $j$:

```wl
StringCases[TKernelSource[TKernelCount[] - 1, "C"], "in1[" ~~ Shortest[__] ~~ "]"]
```

<!-- => {"in1[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(0)) * (int)(8)))]", "in1[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(1)) * (int)(8)))]", "in1[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(2)) * (int)(8)))]", "in1[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(3)) * (int)(8)))]"} -->

## Possible Issues

A vector:

```wl
x = TTensorCreate[Range[1., 8.]]
```

<!-- => a TTensor summary box: shape 8, dtype f32 -->

An elementwise kernel reads its input at the loop variable itself, so the simplifier rewrites nothing:

```wl
TIndexCertificate[x + 1, "Rewrites"]
```

<!-- => {} -->
