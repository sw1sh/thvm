# Verified index simplifier

Stage 1 of [formal_kernels.md](formal_kernels.md): the integer index rules of
tinygrad and thvm, stated as theorems and proved or refuted mechanically. The
rules are tinygrad's `uop/symbolic.py`, `uop/divandmod.py` and the bounds of
`uop/ops.py` (`_min_max`), at tinygrad commit `97da54b9d`, and thvm's
`src/uop/index_simplify.c`. The experiment found two wrong rules in
tinygrad, and in thvm 13 rules that compute a wrong value and 17 that can
introduce a signed overflow the program did not have. The thvm rules are
fixed, except three reassociations kept on purpose, and the fixed rules are
proved. Both rule sets terminate once five value-dependent rules (four in
tinygrad, one in thvm) are set aside, and a test of normal forms on small
terms finds five tinygrad rules thvm lacks and no wrong rewrite in either.

## Method

**The corpus.** `tests/atp/uop_rules/IndexRules.wl` holds 212 rules, 89 from
tinygrad and 123 from thvm, one Association each: hypotheses (what the code
checks before it rewrites: a constant's value, a bound from `vmin`/`vmax` or
`uop_int_bounds`, `uop_term_nonneg`, divisibility) imply that the left side
equals the right side, or for a bound rule, that a value lies in the range
the code claims. Each rule cites its source line. tinygrad divides by floor
(`//` and `%` on Python integers), thvm by C truncation (`UOP_IDIV` and
`UOP_IMOD` render to C `/` and `%`). A constant thvm folds on the host is
computed in 64 bits and truncated to 32 by `uop_iconst`; the corpus writes it
`iconst[e]`.

**Readings.** A rule is checked in up to five readings, chosen by what it
uses:

| Reading | Integers | Meaning of a failure |
| --- | --- | --- |
| Z | unbounded, `iconst` the identity | wrong over the integers |
| C | int32 variables; the left side's operations do not overflow (the program was defined), the right side's must not either, `iconst` wraps | the rewrite introduces undefined behavior or a wrong value |
| W | as C, but the right side wraps like two's-complement hardware | a wrong value on real hardware |
| Bits | bit-blasted at 32 bits (thvm) or 64 (tinygrad), for the bitwise rules | wrong on bit patterns |
| Float | Python's `math.ceil(a/b)` through a double, searched exactly near 2^53 | wrong through rounding |

A rule that fails in C but holds in W only adds undefined behavior: the
rendered C `int` arithmetic overflows where the original did not. thvm's CPU
JIT compiles without `-fwrapv` (`src/backend/cpu/jit.c`), so that is
undefined behavior a C compiler may exploit; tinygrad compiles the same way.

**Instances.** A rule with symbolic constants is nonlinear (a product of a
constant and a variable), outside what `FindInstance` decides. Each such rule
also gets up to three grid instances, its constants fixed to small values
from {-6, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 8, 12}, which leave linear
integer arithmetic. For thvm, edge instances fix the constants to values from
{-2^31, -2^30, -65536, -3, -1, 1, 2, 3, 46341, 65536, 2^30, 2^31 - 1},
chosen so that some folded constant leaves int32.

**Deciders.** Three independent ones:

- the Wolfram Language (`IndexRulesCheck.wl`): `FindInstance` and `Reduce`
  over the integers for the linear readings (a model is accepted only after
  it is substituted back), `SatisfiabilityInstances` for Bits, and an exact
  search for Float;
- FindProof (`bin/tptp_inproc`, the portfolio `TFindProof` calls) on the
  rule's TPTP form, in TFA (typed first-order logic with arithmetic) with
  built-in division (`$quotient_f`, `$remainder_t`, ...) and with division
  axiomatized by its defining equation and range;
- Vampire 5.0.1 (`--mode casc`) on the same files.

The TPTP files read `iconst` as the identity, so the provers decide the Z
reading; C, W, Bits and Float are decided in the Wolfram Language only. A
verdict counts when one decider proves the rule and none refutes it.

## Results

| Status | tinygrad | thvm |
| --- | --- | --- |
| proved | 70 | 107 |
| proved on its grid instances | 13 | 16 |
| refuted | 2 | 0 (7 before the fixes) |
| unknown | 4 | 0 |

`tests/atp/uop_rules/verdicts.tsv` gives each rule's status, the deciders
behind it and, for a refuted rule, the model. A rule proved only on its grid
instances has symbolic constants that make its general form nonlinear, and
no decider closed that form in 60 seconds. In the int32 readings, 78 thvm
rules hold, and 6 hold only on wrapping hardware (the reassociations of
item 4 below); before the fixes, 12 computed a wrong value there and 17 more
could overflow.

No prover answer contradicts a Wolfram Language decision. Before the
fixes, FindProof refuted the six floor-division rules of thvm on its own
(SZS CounterSatisfiable on their 19 built-in-division problems: an explicit
integer model evaluated exactly in the standard model).

### Wrong rules in tinygrad

`c0*x < c1` for positive `c0`, `c1` becomes `x < math.ceil(c1/c0)`
(`uop/symbolic.py:277-278`), and the negative form uses
`math.floor(-c1/-c0)` (`:280-281`). `c1/c0` is a double, so once `c1/c0`
passes 2^53 the ceiling is taken of a rounded value. With `c0 = 2`,
`c1 = 2^54 + 1` and `x = 2^53`, the original `2*x < c1` is true and the
rewrite `x < 2^53` is false; with `c0 = -2`, `c1 = -2^54 - 2` and
`x = 2^53 + 1`, the original is false and the rewrite true. tinygrad's own
simplifier reproduces both. The exact forms are `x < -(-c1 // c0)` and
`(-x) < -((-c1) // (-c0))`; thvm computes the ceiling in integers
(`src/uop/index_simplify.c`, `th.ltmul.pos` and `th.ltmul.neg` are proved).
Index values past 2^53 do not occur in practice, so this is a latent bug;
it is not fixed here, as tinygrad is upstream.

### Wrong rules in thvm, now fixed

1. **Floor-division rules under truncation.** `(c*x + y) / c -> x` and
   `(c*x + y) % c -> y` for `0 <= y < c`, and their deep forms
   `(m*d*x + rest) / d -> m*x + rest/d`, `(c*x + rest) / (n*c) -> x / n` and
   the matching remainders, hold for floor division only. C truncates: at
   `c = 2`, `x = -1`, `y = 1`, `(2*-1 + 1) / 2` is `-1 / 2`, which is 0, and
   the rule says -1. The rules now also require `x >= 0`
   (`uop_term_nonneg`); with it truncation and floor agree.
2. **Nested selects merged into an AND.** `a.where(b.where(t, f), f) ->
   (a & b).where(t, f)` is tinygrad's rule (`uop/symbolic.py:168-169`),
   sound there because a tinygrad WHERE condition is always a bool. thvm's
   IWHERE takes an integer condition and selects on nonzero: `a = 2`,
   `b = 1` select `t`, while `2 & 1` is 0. thvm now merges only conditions
   that are 0 or 1: compares, an AND or OR of them, or an integer bounded to
   [0, 1] (`uop_cond_01`).
3. **Folded constants past int32.** A rule that folds constants on the host
   computes in 64 bits, then `uop_iconst` truncates to 32. Six rules then
   compute a wrong value even with wrapping arithmetic:
   - `c0 + x < c1 -> x < c1 - c0` (and `x - c0 < c1`): at
     `c0 = -2^30`, `c1 = 1610612736`, `x = 536870911` the original is true,
     and `c1 - c0` wraps to a negative constant;
   - `(x//c + a)//d -> (x + a*c)//(c*d)`, `(x//c1)//c2 -> x//(c1*c2)`, the
     div-mod recombination `(b//d)%f*d + b%d -> b%(d*f)` and
     `(a%(k*c) + b)%c -> (a + b)%c`, where a product or the new sum leaves
     int32.

   Each folding site now checks that the folded constant, and where the
   rewrite forms a new sum its upper bound, fit in int32 (`uop_fits_i32`).
4. **Overflow introduced, value right on wrapping hardware.** Seventeen
   more rules failed in C but held in W, among them `(x + c1) + c2 ->
   x + (c1 + c2)` at `c1 = c2 = 2^30`, `x = -2^30`, where the folded `2^31`
   wraps. The same check removes the overflow from 12 of them. The other
   six are three reassociations, as in tinygrad: `(x + c) + y ->
   (x + y) + c`, `(x*c)*y -> (x*y)*c`, and `(y + c0*x) + c1*x ->
   y + (c0+c1)*x` (four variants), whose `(c0+c1)*x` can overflow where
   `y + c0*x` and the sum did not. They stay, as tinygrad (the
   specification of the NN track) performs them too: the value is right on
   wrapping hardware, and the remaining risk is a compiler that exploits
   the overflow.

5. **A host fold with undefined behavior.** Found while tagging the rules
   for the certificate ([certificate_replay.md](certificate_replay.md)):
   the folds of two constants under `>>` and `<<` shifted by any count,
   which C leaves undefined outside [0, 31], on the host as on the device.
   They now decline such a count and leave the node
   (`verified/shift-fold-count-in-range`).

`tests/test_uop_index_simplify.c` checks each fix on the rewritten term
(`verified/...`): it evaluates the simplified tree and a C reference over a
range of inputs. All of these checks failed before the fixes.
`IndexRules.wl` states the fixed guards as hypotheses, and every thvm rule
was decided again with them.

The certificate also named 23 rewrites the corpus had not stated: the
mirror images of the identity rules (`0 * x`, `BitAnd[0, x]`, ...), the
constant folds of two constants (`th.fold.*`), the constant-condition
folds of IWHERE, `(y + x) + x -> y + x*2` and the closure fold that
substitutes into both branches. They are in the corpus and decided like the
rest; `th.comb3.0` is the fourth variant of item 4's reassociation.

### Not decided

Four tinygrad rules, all nonlinear for a reason no instance removes: a
divisor or modulus that is a variable, not a constant.

- `divide_by_gcd` for the remainder, `(g*a) % (g*b) -> (a % b)*g`
  (`uop/divandmod.py:75-79`): true for floor division and any `g != 0`,
  since `g*a/(g*b) = a/b`; the quotient form is proved.
- The bounds of a division whose divisor range excludes 0, the minimum and
  maximum of the four corner quotients, for C division and for floor
  division (`uop/ops.py:985-992`): true because both are monotone in each
  argument while the divisor keeps its sign.
- The bounds of `x % c` for a positive constant `c` (`uop/ops.py:996`),
  stated with `c` symbolic.

## Termination

`IndexRulesOrder.wl` reads each rewrite rule as a term rewrite over
UOp-shaped trees: 68 in tinygrad and 87 in thvm, leaving out the bound rules
(which rewrite nothing) and the exact companions of the two float rules. A
variable-free subterm is one constant `C`, since the simplifier folds it,
and so is every symbol a guard fixes or the right side computes. The host
folds `f(C, ..., C) -> C` join the system. The search is rule removal with
linear polynomial interpretations: each round is an interpretation
`[f](x1, ..., xn) = w_f + a_f (x1 + ... + xn)`, with weights from a linear
program and `a_f` in {1, 2, 3}. Under it every remaining rule decreases
weakly and some strictly; those are removed.

| | tinygrad | thvm |
| --- | --- | --- |
| rewrite rules | 68 | 110 |
| removed by linear interpretations | 59, in 3 rounds | 93, in 2 rounds |
| left, weakly decreasing in every round | 5 | 4 |
| value-dependent, set aside | 4 | 1 |
| instance of a host fold | 0 | 12 |

Only division or remainder gets a coefficient above 1 (2 or 3); addition
and multiplication keep coefficient 1 in every round. The rules left after
the rounds terminate by hand:

- `-1*(x + c) -> -x + -c` and `y*(x + c) -> y*x + y*c` for a constant `y`
  (tinygrad `uop/symbolic.py:250-251`) decrease under `[mul](a, b) = a*b`,
  `[add](a, b) = a + b + 1`, `[C] = 2` over the integers from 2
  (`2x + 6 > 2x + 3`), where the other rules left are equalities.
- `(x + c) + y -> (x + y) + c` and `(x*c)*y -> (x*y)*c`, in both systems,
  move a constant past a non-constant `y`. They decrease the number of
  pairs (constant, non-constant leaf) within one chain of additions or
  multiplications in which the constant comes first. `y` is never a
  constant when they fire: thvm checks it, and in tinygrad the fold
  `(x + c1) + c2 -> x + (c1 + c2)` (`uop/symbolic.py:270`) comes first in
  the same pattern matcher. As bare rewrite rules,
  `(x + c1) + c2 -> (x + c2) + c1` would loop: here termination depends on
  the order the rules are tried in.
- `c0*x < c1 -> -x < ...` for negative `c0` (tinygrad and thvm) and thvm's
  `(c*x + y) % m -> (x*(c % m) + y) % m` change a constant into the range
  their own guard excludes (`c0` becomes -1, `c` becomes `c % m < m`). They
  do not add a pair of the previous measure, so the pair count followed by
  the number of such redexes decreases lexicographically.

So each rule set without its value-dependent rules terminates. Those rules
have a left side that embeds in their right side, or they copy a variable,
so they grow in every simplification order:

- `(x + c)//d -> (x + c%d)//d + c//d` (tinygrad `uop/divandmod.py:101-102`,
  guard `c%d != c`; thvm, guard `c >= d`): the new constant `c%d` lies in
  [0, d), where the guard fails.
- tinygrad's `factor_remainder` for the quotient
  (`uop/divandmod.py:81-94`) copies a term `t1` and replaces its coefficient
  `c1` by `c1 % d`, which fails the guard `c1 % d != c1`.
- tinygrad's `nest_by_factor`, `x//(f*q) -> (x//f)//q` and the remainder
  form (`uop/divandmod.py:55-67`), applies only when `x//f` itself
  simplifies; the corpus states the identity without that condition.
  Without it, the identity and `(x//c1)//c2 -> x//(c1*c2)`
  (`uop/symbolic.py:274`) would loop.

Each of these is bounded by its guard. Whether they terminate together with
the rest is open: it needs an order that reads a constant's value, such as
an interpretation of each constant by its magnitude.

## Missing rules

Completion adds a rule for every critical pair whose two sides do not
rewrite to one term. `tests/atp/uop_rules/canon.py` tests the same property
from the other end. It enumerates every index term up to a size over `x` in
[0, 8), `y` in [0, 6), positive constants, `+`, and `*`, `//`, `%` by a
constant. It simplifies each with tinygrad's `UOp.simplify` and with thvm's
constructors (`tests/atp/probe_uop_canon.c`), then groups the terms by their
values on the whole domain. A normal form whose value differs from its
term's is a wrong rewrite.

| Terms up to 7 nodes (16,454) | tinygrad | thvm |
| --- | --- | --- |
| value classes | 2,411 | 2,411 |
| classes with more than one normal form | 180 | 1,403 |
| wrong normal forms | 0 | 0 |

Up to 9 nodes (382,214 terms, 20,651 value classes) neither system rewrites
wrongly either; tinygrad leaves 3,118 classes with more than one normal
form, thvm 16,596. Equal values on the domain mean equal under the bounds
both simplifiers know for `x` and `y`, so each class with more than one
normal form is a rewrite a complete simplifier would make. Many hold only
for these small bounds, such as `(x*9)//8 -> x` for `x < 8`. The sharper
measure is the comparison of the two systems, as each rule tinygrad applies
is a general one.

The normal forms agree on 11,972 terms, and on 2,434 more up to the order
of `+` and `*` operands. On 659 terms thvm's normal form is larger. Those
come from five tinygrad rules that thvm does not have:

1. distributing a constant over a sum, `(x*2 + 1)*2 -> x*4 + 2`
   (`uop/symbolic.py:251`), the largest group;
2. the remainder of a sum with a constant, `(x + 2) % 2 -> x % 2`
   (`uop/divandmod.py`, `fold_divmod_general`); thvm has the quotient form
   (`th.splitconst`) only;
3. like terms that are not the inner sum's right operand,
   `(x*2 + y) + x -> y + x*3` and `x + (x + 1) -> x*2 + 1`: tinygrad
   matches the operands of `+` and `*` in either order, thvm's rules look
   at one;
4. dividing the numerator and the divisor by their greatest common divisor,
   `(x*2 + 2)//4 -> (x + 1)//2` (`uop/divandmod.py:49-53`);
5. moving a constant out of a nested sum, `x + (y + 1) -> (x + y) + 1`, so
   that `(x + (y + 1)) + 1` folds to `(x + y) + 2`.

On 1,228 more terms the two differ at equal size, from the same rules
(distribution alone accounts for most) and tinygrad's
`(x*3)//2 -> x + x//2` (`uop/divandmod.py:81-94`). On 161 terms tinygrad's
normal form is larger, almost all its factored
remainder `(x*4) % 6 -> ((x*2) % 3)*2` (`uop/divandmod.py:49-53`), a form
tinygrad chooses. Porting the five rules, each with the int32 guards of the
fixes above, would bring thvm's index normal forms to tinygrad's on these
terms; it changes the index expressions of most generated kernels, so it is
left to its own change.

## Reproducing

The Wolfram Language checks need a kernel (run them memory-capped); the
provers need `make bin/tptp_inproc` and a Vampire binary.

```bash
cd tests/atp/uop_rules
wolframscript -f run.wls emit out                 # out/tptp/*.p, manifest.tsv, rules.tsv
wolframscript -f run.wls check out 0 1 20         # out/wl-0.tsv: every problem, 20 s each
VAMPIRE=/path/to/vampire ./prove.sh out 60        # out/provers.tsv
python3 merge.py verdicts.tsv out                 # one status per rule
wolframscript -f run.wls order                    # the termination rounds
python3 canon.py emit canon 7                     # the canonical-forms test
python3 canon.py tinygrad canon                   # with tinygrad on PYTHONPATH (Python 3.11 or later)
../../../bin/probe_uop_canon canon/terms.txt 8 6 > canon/th.tsv   # make bin/probe_uop_canon
python3 canon.py report canon
```

## Next

The rest of stage 1: a termination order that covers the value-dependent
rules, the five missing rules above, and symbolic completion over the set
with AC for addition and multiplication (confluence), which would also find
missing rules outside the enumerated terms. The rounds' interpretations are
AC-compatible (coefficient 1 on addition and multiplication), so they carry
over to rewriting modulo AC.

FindProof gives `$remainder_t` and `$remainder_f` only their defining
equation, without the range (`docs/ATP/typed_first_order.md`), so some
rules over remainders are proved only in the axiomatized files; adding the
range axioms would let the built-in files close too.
