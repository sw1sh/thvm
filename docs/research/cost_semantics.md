# Cost: a writer beside the value, and thvm's estimate as a closed form

Stage 4 of [formal_kernels.md](formal_kernels.md). A kernel's cost (its
operations and the bytes it moves) should be a function of the same term
that has its value, in closed form in the shape variables, so that a
compiler rewrite can be shown not to make a kernel slower and a roofline
bound can be read off without running anything. There are three pieces:

- `tests/atp/kernel_cost/KernelCost.wl` gives the index expressions of
  [certificate_replay.md](certificate_replay.md) a cost by a writer, proves
  that the cost never changes the value and does not depend on the inputs,
  and proves that every expression's value depends only on the inputs it
  reads.
- The same file states the cost of every index rule of tinygrad and thvm
  and proves, rule by rule, that the right side costs no more than the left,
  or reports by how much it can cost more.
- `src/codegen/profile.c`, thvm's port of tinygrad's `Estimates`, now keeps
  a kernel's ops and bytes as a closed form in its loop extents. Checking it
  against tinygrad found and fixed two defects;
  `tests/test_kernel_estimates.c` holds it to the closed forms.

## The writer

The writer is the calf style of cost semantics: one structural recursion
returns the pair of an expression's value and its cost, each operation
adding 1 to its operands' costs. Over the `uop` type of
`tests/atp/uop_rules/UOpCertificate.wl` (constants, variables, `+`, `-`,
`*`, C's `/` and `%`, `<`, `&&` and IWHERE):

| Declaration | Statement |
| --- | --- |
| `uopRun[g, e]` | the writer: `pair[value, cost]` in environment `g` |
| `uopCost[e]` | the cost alone, by recursion with no environment |
| `uopRunValue` | `uopRun[g, e]["first"] == uopValue[g, e]`: the cost is beside the value and never changes it (noninterference) |
| `uopRunCost` | `uopRun[g, e]["second"] == uopCost[e]` |
| `uopRunOblivious` | `uopRun[g1, e]["second"] == uopRun[g2, e]["second"]`: no input changes the cost (IWHERE evaluates both branches, as the rendered select does) |
| `uopAgree[g1, g2, e]` | the proposition, by recursion into `TypeUniverse[0]`, that `g1` and `g2` agree on every variable `e` reads |
| `uopLocal` | `uopAgree[g1, g2, e]` implies `uopValue[g1, e] == uopValue[g2, e]` |

`uopLocal` is the base of the input/output (I/O) lower bound every kernel
obeys. Its contrapositive is the compulsory read: if a function's value
changes with input k while the other inputs stay fixed, every expression
that computes it reads k. A kernel for the function therefore moves at
least the bytes of the inputs it depends on and of its outputs. That is the
memory floor of a roofline bound, and it holds whatever the schedule. The
pebbling bounds that depend on the size of fast memory (matmul's
`mnk / sqrt(S)`) are stronger and not proved here.

## The cost of the rules

A rule `l -> r` of `tests/atp/uop_rules/IndexRules.wl` is read through
`IndexRulesOrder.wl`'s trees, the same reading Stage 1's termination check
uses. tinygrad's rules are read as tinygrad's UOps, where `x - y` is
`x + y*-1`, and thvm's rules keep ISUB. The rule becomes two terms of a
small type, `costTerm`, and they are counted as follows:

- a variable of the rule is a leaf of any cost `rho[k]`, because it stands
  for any subterm;
- a subterm free of variables is one constant, because the simplifier
  folds it to a CONST (the rule's constants, symbols a hypothesis fixes from
  them, symbols of the right side only and host folds all count);
- a division or remainder costs `w`, and every other operation costs 1.

For each rule, `w0` is the least weight `w >= 1` at and above which the
right side never costs more than the left, whatever its variables cost.
The rule's theorem `cost.<ID>` states
`ForAll[{w, rho}, w0 <= w => costOf[w, rho, r] <= costOf[w, rho, l]]`, and
`LinearArithmetic` proves it once the two counts are unfolded.

| Outcome | Rules |
| --- | --- |
| never costs more at unit cost (`w0 = 1`) | 173 |
| never costs more once a division costs 3 operations | 1 (`tg.dm.constres`: `x % y` becomes `x - q*y`) |
| can cost more at every weight | 6 |
| no rewrite: a bound, not a rule to apply | 32 |

The six that can cost more:

| Rule | Left less right | Why |
| --- | --- | --- |
| `tg.dm.splitconst` | -1 | `(x + c) / d` splits `c` into `c % d` and `c / d`: one more addition, so that later rules see `c % d` |
| `th.splitconst` | -1 | thvm's port of the same split |
| `tg.dm.gcdrem.mod` | -1 | a remainder by `g*cp` becomes one by `cp`, times `g`, plus `k0 % g` |
| `tg.dm.nestfactor.div` | -w | `x / (f*q)` becomes `(x / f) / q`: one more division |
| `tg.dm.nestfactor.mod` | -4 - r0 - w | copies the variable `t` |
| `tg.dm.factorrem.div` | -1 - r0 | copies the variable `t1` |

The factor rules are only half of what tinygrad does: `nest_by_factor`
(`uop/divandmod.py:55-67`) keeps the rewrite only when the inner division
then folds, which `IndexRules.wl` does not record. The constant splits are
canonicalization steps. So no rule as tinygrad or thvm applies it makes an
index expression cost more for its own sake, but the cost argument alone
does not show that the simplifier terminates: that is Stage 1's
termination certificate.

## thvm's estimate as a closed form

`cg_kernel_estimates` ports tinygrad's `Estimates.from_uops`
(`renderer/__init__.py:21-61`) to the lifted DAG (directed acyclic graph)
of a kernel. A node runs once per value of the RANGE axes it reads. An ALU
(arithmetic and logic) node charges the product of their
extents in operations, and a REDUCE charges one combine per iteration of
its source. A buffer's loads, and separately its stores, charge the bytes
their addresses span, capped at the buffer's size. The walk now keeps
those charges as a closed form: ops is a sum of terms, each a coefficient
times the product of some axes' extents, and a buffer's bytes are the sum
of its terms, capped. Each call evaluates the form at the bound values of
the symbolic dimensions, as tinygrad's `sym_infer` evaluates its symbolic
`Estimates` at every dispatch (`engine/realize.py:70-71`).

Checking the estimate against tinygrad found two defects, both fixed:

| Defect | Before | After |
| --- | --- | --- |
| A symbolic extent entered the product packed (`KVAR_FLAG \| id`), about 2^31 per symbolic axis | add of two `{n}` f32 tensors: 2,147,483,649 ops and 25,769,803,788 bytes at every n | n ops, 12n bytes |
| Address arithmetic was counted; tinygrad estimates kernels with `ignore_indexing=True` (`codegen/__init__.py:437` at the pinned commit), which leaves out every ALU node an address reads | reduce of `{n,3}` over its last axis: 7n ops (the address `r0*3 + r1`) | 3n ops |

The exclusion follows tinygrad by structure, not by opcode: a node that
an INDEX_E or STORE address reads is not charged. Excluding by opcode would
be wrong because IWHERE and the integer division and bit operations are
value operations too. Without the exclusion, the count also depended on
the schedule: a concrete `{n,7}` kernel merges its two loops into one of
7n and has no address arithmetic, while the symbolic kernel keeps two loops
(a packed extent holds one variable) and computes `r0*7 + r1`.

`tests/test_kernel_estimates.c` realizes each program at n = 5, 13 and 16,
once with n concrete and once with n a symbolic dimension. It requires the
two counts to be equal and to match the closed forms:

| Program | Ops | Bytes | Compulsory bytes |
| --- | --- | --- | --- |
| add `{n} + {n}` | n | 12n | 12n |
| sum `{n,3}` over its last axis | 3n | 16n | 16n |
| `exp2({n,7}) * {n,7}` | 14n | 84n | 84n |

Against the old estimate the test fails 12 times. Each estimate equals the
compulsory traffic of its function (every input read once, the output
written once), so for these kernels the memory floor of `uopLocal` is
reached.

## What is trusted

The TypeTheory kernel, which checks every proof; the translation of a rule
to its cost terms (`IndexRulesOrder.wl`'s parser, shared with Stage 1, and
`toCost` in `KernelCost.wl`); and, for the C side, the test's closed forms,
which are derived by hand and checked at three values of n, not proved for
every n.

## Limits

- The writer covers the index language, not whole kernels. Extending it to
  loads, stores, ranges and reductions is the same construction over a
  larger term type: cost of a range is its extent times its body's cost,
  and the estimate's closed form is then that recursion's normal form.
- The rule costs count index operations in a unit model with one weight
  for division. Real costs differ by operation and by device; Stage 5's
  machine records supply them.
- `uopLocal` gives the compulsory floor only; bounds that depend on fast
  memory size are not proved.
- The estimate counts what tinygrad counts. It does not see caches,
  coalescing or launch overhead.

## Reproducing

```bash
make bin/test_kernel_estimates && bin/test_kernel_estimates
cd tests/atp/kernel_cost
TYPETHEORY=/path/to/TypeTheory wolframscript -f run.wls
```

Run the TypeTheory check memory-capped. It takes about a minute on two
cores and proves all 183 declarations.
