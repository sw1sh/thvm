# A learned clause priority

A clausal lane picks its next clause from two queues: by age, and by weight. In a
lane with `net` set (`FofPpCfg`, `tools/atp_cli/fof_split.c`) a small neural net
orders the weight queue instead (`src/fol/pri_net.c`, weights in `pri_net.h`).
Literal selection, ordering, simplifications and the age queue stay as they are.

One lane uses it: `vamp-x-tgt-net`, `vamp-x-tgt` with ten selections by the net to
one by age. On first-order (FOF) input outside the effectively propositional
fragment it runs twice (`tools/atp_cli/tptp_portfolio.c`, seconds of a 15 s wall): for
0.25 s right after the first probe of the model search (`TPTP_OPEN_SLOTS`, up to 2,000
clauses), and later for longer. The later slot is 3 s in the table for small
inputs, 2 s in the one for large inputs
([casc_strategy.md](casc_strategy.md#first-order-inputs-fitted-slots)), and 3 s
after the model search below 12 clauses (`TPTP_NET_SLOTS`).

## The net

A clause is described by 50 numbers that do not name its symbols: literals,
equalities, weight, depth, variables; how often the problem uses its symbols, how
many of them the goal has, and how many input clauses lie between them and the
goal; the inference, the parents' weights; and the size and shape of the problem.
Each goes through log(1 + x), then through one hidden layer of 32 units to one
value (`cnf_pf_net`).

The net was trained on finished proofs to rank the clauses of a proof above the
others the search selected. A clause is scored once, when it is stored. The input
clauses are scored again at the first selection, when all of them are in and the
goal's symbols are known.

A lane under the net cannot have split queues, which order clauses in several ways
at once, or limited resources, which discard clauses by the order the net
replaces.

## What it gains

Against the same portfolio without the lane, at a 15 s wall on one core, both on the
same machine, with the lane for 3 s before everything else. No version of any of the first-order theorems was used in training:

| Problems | Without | With the lane |
| --- | --- | --- |
| 987 first-order theorems of TPTP, proved | 668 | 690 (23 gained, 1 lost) |
| of these, the 343 that no earlier test had used | 217 | 229 (12 gained, 0 lost) |
| 743 satisfiable first-order problems, answered, mean of three runs | 545 | 546 |
| 130 clausal problems, answered | 96 | 96 |

The strict checker accepts 689 of the 690 proofs and leaves SWX040+1 undecided. The
price is time: 46 of the 667 problems that both prove take over 2 s longer. That is
why the lane now opens for 0.25 s only; what the split changes is measured in
[casc_strategy.md](casc_strategy.md#first-order-inputs-fitted-slots).

The gain comes from the net and not from one more lane. On the same 987 theorems, in an
earlier build, the lane for 3 s proves:

| Order of the weight queue | Proved |
| --- | --- |
| No such lane | 667 |
| The lane as `vamp-x-tgt` ships | 669 |
| By weight, at the net's ratio of ten to one | 674 |
| By the net | 690 |

It was also tried on clausal (CNF) input, among other lanes under the net, chosen
for each problem at hand. On 1,046 problems that gained 5 proofs and lost 4, so
CNF input does not use it.

## Debugging

`THVM_TPTP_LANE=vamp-x-tgt-net` runs the lane alone over the whole wall, and
`net=1` puts any lane given as `THVM_TPTP_LANE=cfg:..` under the net.
`tests/atp/atp_inproc_net.sh` covers the lane and its proof under the strict
checker, `fol/pri-net` in `tests/atp/test_fol.c` the features.
