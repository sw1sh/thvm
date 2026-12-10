# Certificate replay: the index simplifier checked in TypeTheory

Stage 2 of [formal_kernels.md](formal_kernels.md). Stage 1
([verified_simplifier.md](verified_simplifier.md)) proved the index rules
once, as statements about integers. Here the simplifier records what it
actually did while thvm compiles real kernels, a certificate of rewrite
steps, and the TypeTheory kernel (the WolframInstitute/TypeTheory paclet, a
checker for the Calculus of Inductive Constructions) checks a proof that
every step kept the value of the address it rewrote.

On twelve programs (five conv2d configurations, conv_transpose2d,
max_pool2d, a matmul of transposed operands, softmax, layernorm, tri and a
chain of pad, permute, shrink, flip and reshape) the simplifier made 393
rewrites, 239 of them distinct, over 574 index nodes, and named the rule of
every one. TypeTheory proves all 239; the kernel checks each proof as a
theorem of one environment. The replay takes about 10 minutes on two cores.

## The certificate

`src/uop/cert.c` keeps the steps. Every return of
`src/uop/index_simplify.c` that rewrites a node names its rule through
`uop_rule("th.xxx", t)`, the ID of the rule in
`tests/atp/uop_rules/IndexRules.wl`; a site that serves several rules
computes the ID (`th.comb3.0` to `th.comb3`, `th.wherec.t` or
`th.wherec.f`). While `uop_cert_begin()` has the certificate on,
`uop_int_binary` and `uop_iwhere` (`src/uop/index.c`) record each rewrite as
a step: the opcode and operands asked for, the node given and the rule.
Nested rewrites keep their own rules: a rewrite whose right side is built by
further constructor calls records those calls as steps of their own, before
its own step. The steps hold nodes, so a collection evacuates them with the
other side tables (`src/heap/collect.c`).

`tests/atp/probe_uop_cert.c` realizes the twelve programs with the
certificate on and writes it as a Wolfram Language association: the nodes
(`{id, "IADD", a, b}`, `{id, "CONST", v}`, `{id, "RANGE", axis, extent}`,
`{id, "IWHERE", c, t, f}`, `{id, "INVALID"}`, `{id, "LEAF", opcode}`) and
the steps (`{rule, opcode, operands..., result}`), each distinct step once.
An OPT node (an upcast or unroll axis after a split) is its target, the
range it splits off, as the renderers print it and as `uop_int_bounds`
bounds it. Since bounds see through an OPT (stage 6,
[machine_code.md](machine_code.md)), the simplifier folds through split
axes, which took the count from 149 distinct rewrites to 176; the rules
ported from tinygrad (verified_simplifier.md, "Missing rules") took it to
239.

Tagging the returns found one more bug, outside what stage 1 had stated:
the folds of two constants under `>>` and `<<` shifted by any count, which
C leaves undefined outside [0, 31]. They now decline such a count
(`verified/shift-fold-count-in-range` in `tests/test_uop_index_simplify.c`).
It also named 23 rewrites the corpus lacked (mirror images of identities,
constant folds, the folds of a constant IWHERE condition); they are now in
the corpus and decided like the rest
([verified_simplifier.md](verified_simplifier.md)).

## The semantics

`tests/atp/uop_rules/UOpCertificate.wl` declares, over TypeTheory's
integers:

- `"uop"`, an inductive type of index expressions: integer constants,
  variables (numbered), `+`, `-`, `*`, C's truncating `/` and `%`, `<`,
  `&` and IWHERE;
- `"uopValue"[g, e]`, the exact value of `e` by structural recursion, where
  `g` gives each variable's value;
- `"cQuotient"`, C's quotient (the quotient of the absolute values, negated
  when exactly one operand is negative), `"cRemainder"` (`x - y*(x / y)`),
  `"integerLessValue"` (`<` as 1 or 0) and `"integerSelect"` (IWHERE: the
  first value where the condition is not 0).

`&` is the product, which is C's `&` on the 0/1 conditions the simplifier
joins with it. Values are exact integers: whether the rendered int32
arithmetic overflows is stage 1's C and W readings, decided per rule.

A certificate node becomes a `"uop"` term: a RANGE is the variable of its
node number, any other leaf (INVALID, a value loaded from a buffer) the
variable of its number too, so a proof holds for every value of it. A step
states, for every environment `g`,

```
uopValue[g, asked] == uopValue[g, given]
```

with both sides built from the node table, not from the rule. A wrong rule
tag cannot make a false step pass; it only picks a method that fails.

## Proof methods

| Method | How a step is proved | Rules | Steps | Seconds |
| --- | --- | --- | --- | --- |
| Ring | unfold both values to integer terms (`%` becomes `x - y*(x / y)`), then the `Ring` tactic | `th.mul1`, `th.mul1.l`, `th.mulcc`, `th.add0`, `th.add0.r`, `th.and1`, `th.and1.l`, `th.csubadd`, `th.csubcsub`, `th.recomb1`, `th.distribute`, `th.constend`, `th.constend.r`, `th.comb3.r.1` | 134 | 14.1 |
| Computation | the condition is a constant; `Reflexivity` | `th.wherec.t`, `th.wherec.f` | 16 | 0.8 |
| Lemma | instance of a rule proved once in TypeTheory | `th.whereand` | 1 | 0.4 |
| Exhaustive | every point of the RANGE variables' domain | `th.canceldiv`, `th.cancelmod`, `th.residue`, `th.factorrem`, `th.gcddiv`, `th.ltbounds.0`, `th.ltbounds.1`, `th.gtbounds.1`, `th.affinediv`, `th.affinemod`, `th.ltdiv.pos`, `th.fold.and` | 88 | 242.4 |

**Ring.** Most index rules are identities of commutative rings once C's
remainder is written as `x - y*(x / y)` and the quotient is left opaque:
`(base % d)*m + (base / d)*(d*m) -> base*m` (`th.recomb1`) is one. These
steps hold for every value of every variable, any shape.

**Lemma.** `th.whereand`, `where(a, where(b, t, f), f) -> where(a & b, t,
f)` for conditions `a` and `b`, is proved once as the theorem
`"integerSelectAnd"` (for `a` and `b` each 0 or 1), by cases on `a` and `b`.
A step is an instance: its 0/1 hypotheses come from the conditions'
structure (`"integerLessValueBoolean"`: `<` gives 0 or 1;
`"integerMultiplicationBoolean"`: so does a product of such). The step in
this certificate guards a padded load whose inner condition reads the
INVALID leaf through a remainder, so no finite enumeration could prove it;
the lemma proves it for every value of every variable.

**Exhaustive.** The bound-dependent rules (`th.cancelmod`: `x % c -> x`
when `0 <= x < c`; `th.residue`, `th.ltbounds.*`, and the affine division
and remainder rules) hold because of the RANGE variables' extents. Each
RANGE becomes a natural number below its extent, and the statement
`ForAll[g, ForAll[n1, n1 < e1 => ... value == value]]` follows from
`"boundedForAllIntroduction"`, which proves a bounded universal statement
from one proof per point (`"allBelow"[p, m]` is `p[0] && ... && p[m - 1]`).
Each point is proved by `"decideSoundness"` from `"integerEqualityDecidable"`,
which the kernel computes to `"true"`. The largest domain here has 81
points. These steps hold for the extents of this compilation, not for every
extent; stage 1's statements of the same rules, with the bounds as
hypotheses, are what a lemma would prove for every shape.

## What is trusted

The TypeTheory kernel checks every proof term. Outside it are the
translation from the node table to `"uop"` terms (a dozen lines of
`UOpTerm`), the declarations of the semantics, and the claim that the
probe's nodes are the simplifier's. The replay first decides the semantics'
C operations on signed literals against the values C gives (`/` and `%`
for every sign of either operand, `<` and IWHERE: `UOpSemanticsCheck`) and
stops on any difference. The method a rule uses is not
trusted: a step proved by any method is a theorem about the nodes.

## Limits

- The certificate covers `uop_int_binary` and `uop_iwhere`. The other
  rewriters of the index path (`src/uop/simplify_ranges.c`,
  `src/uop/graph_rewrite.c`) record nothing yet.
- The Exhaustive steps are proved for one compilation's extents. Lemmas for
  the bound-dependent rules, with the bounds as hypotheses from stage 1's
  bound rules (`th.b.*`), would make every step shape-independent, which
  symbolic shapes need. They need truncating division in TypeTheory beyond
  what its NumberTheory library states for natural numbers.
- The theorem proved is about addresses: each simplified index equals the
  one asked for. The kernel-level theorem of the plan, the kernel's output
  equals the tensor program's denotation, is
  [kernel_value.md](kernel_value.md)'s, with the semantics of loads, stores
  and reductions over buffers.
- The steps are about exact integers. That the rendered text computes them
  without overflow is stage 6's check of each address
  ([machine_code.md](machine_code.md)), not a property of the steps.

## Reproducing

```bash
make bin/probe_uop_cert
bin/probe_uop_cert cert.wl                      # the certificate of the twelve programs
cd tests/atp/uop_rules
TYPETHEORY=/path/to/TypeTheory wolframscript -f run.wls replay ../../../cert.wl
```

The replay prints the semantics check, the steps by rule, method and
outcome, and each method's steps and seconds, and fails unless the
semantics agree with C, every step is proved and every proof checks. Run it
memory-capped.

From the Wolfram Language, `TIndexCertificate[expr]` realizes any tensor
expression with the certificate on and gives the same association (the
writer is `uop_cert_write`, `src/uop/cert.c`), which `UOpCertificate.wl`
replays as it replays the probe's; `TIndexCertificate[expr, "Rewrites"]`
writes each step in C.
