---
Template: TechNote
Name: FormalKernels
Title: 14. Proving Kernels Correct and Fast
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/tutorial/FormalKernels
Keywords: [formal verification, kernel, index arithmetic, certificate, simplifier, theorem proving, TPTP, cost, roofline, lower bound, autotuning, RTL, Verilog]
RelatedGuides: [THVMLink]
RelatedTutorials: [Tensors, ATP, TPTPImport]
---

A compiled kernel can go wrong in two ways: it can compute something other than the tensor program it came from, or it can be slower than it has to be. THVMLink states the facts behind both claims so that a prover can check them. Its compiler rewrites the index arithmetic of every kernel, and it records each rewrite together with the rule that justifies it; each rule is a theorem about C's integer arithmetic. It estimates what a run computes and moves, and from a record of the machine it derives the floor, the least time any run can take. This tutorial follows one kernel, the transpose of a matrix, through each of these.

| | |
| --- | --- |
| <code>[TIndexCertificate]()[*expr*, "Rewrites"]</code> | the rewrites of index arithmetic made while scheduling *expr*, each with its rule |
| <code>[TFindProof]()["TPTP" -> *text*]</code> | prove a statement of typed first-order logic with arithmetic, given in the TPTP (Thousands of Problems for Theorem Provers) format |
| <code>*kernel*["Flops"]</code>, <code>*kernel*["Bytes"]</code> | the arithmetic operations and the bytes of one run of a kernel |
| <code>*kernel*["FloorUs"]</code> | the least time, in microseconds, any run of the kernel can take on this machine |
| <code>*kernel*["FloorTerms"]</code> | the least time each resource of the machine needs on its own |

## Scheduling a transpose

A vector of 32 numbers:

```wl
x = TTensorCreate[Range[1., 32.]]
```
<!-- => a TTensor summary box: shape 32, dtype f32 -->

Read as a matrix of 4 rows and 8 columns, transposed, and flattened back to a vector, it becomes a lazy graph. Nothing is computed yet:

```wl
t = ArrayReshape[Transpose[ArrayReshape[x, {4, 8}]], {32}]
```
<!-- => a TTerm summary box: a lazy graph of shape 32 -->

The element at position $i$ of the result is the element at row $i \bmod 4$ and column $\lfloor i/4 \rfloor$ of the matrix, which is element $8 (i \bmod 4) + \lfloor i/4 \rfloor$ of `x`. Scheduling turns the flat position into loops and simplifies the address. [TIndexCertificate]() realizes the graph and gives every rewrite the index simplifier made on the way, each with the rule it applied:

```wl
TIndexCertificate[t, "Rewrites"]
```
<!-- => {"th.mul1" -> ("a0 * 1" -> "a0"), "th.recomb1" -> ("((a0 / 4) * 4) + (a0 % 4)" -> "a0"), "th.affinediv" -> ("((a0 * 4) + a1) / 4" -> "a0"), "th.affinemod" -> ("((a0 * 4) + a1) % 4" -> "a1")} -->

The loop variables are written as the kernel's source names them. Before the loop is split, `a0` is the flat position $i$, running over 32 values, and `((a0 / 4) * 4) + (a0 % 4)` is $i$ again, by the rule `"th.recomb1"`. The split makes two loops, `a0` over 8 values and `a1` over 4, with $i = 4 a_0 + a_1$. Then `((a0 * 4) + a1) / 4` is `a0` by the rule `"th.affinediv"`, and `((a0 * 4) + a1) % 4` is `a1` by `"th.affinemod"`, both because `a1` lies between 0 and 3. The kernel the schedule made is the newest one:

```wl
k = TKernel[TKernelCount[] - 1]
```
<!-- => a TKernel summary box: kernel 1, 1 input, output numel 32, output dtype f32 -->

Its loops, in the C source the central processing unit (CPU) back end compiles, use only the simplified addresses. The scheduler has also turned the loop over `a1` into the four lanes of one vector store, so each pass of the loop over `a0` writes four results at once and reads the input at `a0 + 8 * j` for $j$ from 0 to 3. No division is left:

```wl
First[StringCases[TKernelSource[k["Kid"], "C"], "for (uint" ~~ __ ~~ EndOfString]]
```
<!-- => "for (uint a0 = 0; a0 < 8; a0++) {\n    #pragma clang loop vectorize(disable)\n    for (uint a1 = 0; a1 < 1; a1++) {\n      *((float4*)(&out[(((int)(a0) * (int)(4)) + (((int)(a1) * (int)(4)) + (int)(0)))])) = (float4){in0[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(0)) * (int)(8)))], in0[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(1)) * (int)(8)))], in0[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(2)) * (int)(8)))], in0[((int)(a0) + ((((int)(a1) * (int)(4)) + (int)(3)) * (int)(8)))]};\n    }\n  }\n}\n" -->

The result is the transpose:

```wl
Normal[TRealize[t]]
```
<!-- => {1., 9., 17., 25., 2., 10., 18., 26., 3., 11., 19., 27., 4., 12., 20., 28., 5., 13., 21., 29., 6., 14., 22., 30., 7., 15., 23., 31., 8., 16., 24., 32.} -->

## The rules are theorems

The rule `"th.affinediv"` says that in C's integer arithmetic, `(c * x + y) / c` equals `x` whenever $c > 0$, $x \ge 0$ and $0 \le y < c$. The kernel is correct only if this holds for all such values, not only for the ones a test happens to try. C's division truncates toward zero, and the remainder takes the sign of the dividend. In TPTP, the format automated theorem provers read, the two operations can be declared as functions with axioms that say exactly that:

```wl
division = "tff(quotient_type, type, quotient: ($int * $int) > $int).
tff(remainder_type, type, remainder: ($int * $int) > $int).
tff(division, axiom, ![A: $int, B: $int]: (B != 0 => A = $sum($product(B, quotient(A, B)), remainder(A, B)))).
tff(remainder_pp, axiom, ![A: $int, B: $int]: (($greatereq(A, 0) & $greater(B, 0)) => ($lesseq(0, remainder(A, B)) & $less(remainder(A, B), B)))).
tff(remainder_pn, axiom, ![A: $int, B: $int]: (($greatereq(A, 0) & $less(B, 0)) => ($lesseq(0, remainder(A, B)) & $less(remainder(A, B), $uminus(B))))).
tff(remainder_np, axiom, ![A: $int, B: $int]: (($less(A, 0) & $greater(B, 0)) => ($less($uminus(B), remainder(A, B)) & $lesseq(remainder(A, B), 0)))).
tff(remainder_nn, axiom, ![A: $int, B: $int]: (($less(A, 0) & $less(B, 0)) => ($less(B, remainder(A, B)) & $lesseq(remainder(A, B), 0)))).
";
```

The rule, as a conjecture for all integers $x$, $y$ and $z$, with $z$ the divisor:

```wl
affineDivision = "tff(affine_division, conjecture, ![X: $int, Y: $int, Z: $int]:
    (($greater(Z, 0) & $greatereq(X, 0) & $greatereq(Y, 0) & $less(Y, Z)) => quotient($sum($product(Z, X), Y), Z) = X)).";
```

[TFindProof]() proves it with thvm's prover for typed arithmetic:

```wl
TFindProof["TPTP" -> division <> affineDivision]
```
<!-- => a TProofObject summary box: typed arithmetic, status Theorem -->

The proof needs only the defining equation of division and the bounds of the remainder of a nonnegative number by a positive one:

```wl
TFindProof["TPTP" -> division <> affineDivision, "UsedAxioms"]
```
<!-- => {"division", "remainder_pp"} -->

Each hypothesis matters. Without $y \ge 0$ the rule is false, and the prover finds that the conjecture does not follow. TPTP has C's truncating division built in as `$quotient_t`, which this statement uses:

```wl
TFindProof["TPTP" -> "tff(affine_division, conjecture, ![X: $int, Y: $int]:
    (($greatereq(X, 0) & $less(Y, 4)) => $quotient_t($sum($product(4, X), Y), 4) = X)).", "Status"]
```
<!-- => "CounterSatisfiable" -->

With $x = 1$ and $y = -1$, `(4 * 1 - 1) / 4` is 0 in C, not 1. [IntegerPart]() truncates toward zero as C's division does:

```wl
IntegerPart[(4*1 - 1)/4]
```
<!-- => 0 -->

thvm's simplifier checks the hypotheses, from the bounds of each loop variable, before it rewrites. Stating all of its rules this way and deciding each one found 13 that computed a wrong value for some inputs and 17 that could overflow where the program did not. All are fixed, except three reorderings of sums kept on purpose, which hold on hardware whose integer arithmetic wraps around.

## What a run costs

A kernel's `"Flops"` and `"Bytes"` are what one run computes and moves, read off the kernel's loops before it runs. The transpose only moves data, so it does no arithmetic:

```wl
k["Flops"]
```
<!-- => 0 -->

It reads the 32 numbers of 4 bytes each and writes them again:

```wl
k["Bytes"]
```
<!-- => 256 -->

The estimate is a closed form in the loop extents, so it scales with the kernel. A vector of $2^{22}$ numbers, 16 megabytes:

```wl
big = TTensorCreate[N[Range[2^22]]];
```

Its transpose as a matrix of 2048 rows and 2048 columns, scheduled but not run:

```wl
kBig = TKernel[TMaterialize[ArrayReshape[Transpose[ArrayReshape[big, {2048, 2048}]], {2^22}]]]
```
<!-- => a TKernel summary box: kernel 3, 1 input, output numel 4194304, output dtype f32 -->

It moves 32 megabytes:

```wl
kBig["Bytes"]
```
<!-- => 33554432 -->

## The least time a run can take

A machine can do only so much in one cycle: issue so many operations, load and store so many bytes, move so many bytes from memory. A run that must load $w$ bytes, on a machine that loads at most $c$ bytes per cycle, takes at least $w/c$ cycles, and the same holds for each resource. The largest of these quotients is the floor, the least time any run can take. `"FloorTerms"` gives each quotient in microseconds, from the record THVMLink keeps for the machine the kernel runs on:

```wl
Normal[kBig["FloorTerms"]]
```
<!-- => {"Ops" -> 0., "FloatOps" -> 0., "Loads" -> 42.2813, "Stores" -> 84.5626, "Memory" -> 0.}, on a 2-core AMD EPYC virtual machine; the times depend on the machine -->

`"FloorUs"` is the largest of them:

```wl
kBig["FloorUs"]
```
<!-- => 84.5626, on the same machine -->

A run cannot beat the floor. To measure one, record the transpose with [TJit]() and replay it:

```wl
step = TJit[Function[{}, TRealize[ArrayReshape[Transpose[ArrayReshape[big, {2048, 2048}]], {2^22}]]]];
```

The first application records the kernel, and the replays that follow run it again without scheduling:

```wl
step[];
```

The time of one replay, in microseconds:

```wl
replayUs = 10^6 First[AbsoluteTiming[Do[step[], 10]]]/10
```
<!-- => 23562., on the same machine -->

The replay takes far longer than the floor:

```wl
replayUs/kBig["FloorUs"]
```
<!-- => 278.6, on the same machine -->

The floor counts bytes, not the order in which they are read. Reading the 2048 by 2048 matrix down its columns jumps 8 kilobytes between consecutive loads, so nearly every load misses the cache, which no bound on bytes per cycle sees. A floor this far below the measured time says that a better schedule might exist, such as one that transposes tile by tile; a time close to the floor says that none can be much faster.

The bound itself is a theorem, proved in the TypeTheory paclet for every capacity and every demand: if no cycle uses more than $c$ of a resource, a run of $t$ cycles that needs $w$ of it has $w \le c\,t$. Another theorem shows that an affine address whose coefficients each exceed the span of the ones before reads distinct elements at distinct points of its loops, which is why the loads of the transpose count every byte once. thvm's autotuner uses the floor to skip candidates without compiling them: a candidate whose floor exceeds the best time measured so far by more than one tick of the timer cannot be faster, and that too is a theorem.

## From the chip's design

The floor rests on the machine's record: how many operations and bytes it handles per cycle, taken from the vendor's figures and from measurements. Where a chip's design is public, those figures can be proved too. For tiny-gpu, a small graphics processor written in Verilog, model checking proves from the design itself that every instruction takes $f + 8$ cycles, and every load and store $f + d + 10$, where $f$ is the wait for the instruction fetch and $d$ the wait for the slowest data request, for every program and every timing of the memory. A program's time on one core is then a count of its instructions times proved costs. On the whole chip, where two cores share the memories, it also proves how long a core can wait for the other: at most 4 cycles more for a fetch and 12 more for a load of two threads, and it finds a run that waits exactly that long.

The research notes behind this tutorial, with the full results of each step, are in the [thvm source repository](https://github.com/sw1sh/thvm/blob/main/docs/research/formal_kernels.md).
