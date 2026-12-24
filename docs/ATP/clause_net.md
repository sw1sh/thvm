# A learned clause priority

A clausal lane picks its next clause from two queues: by age, and by weight. In a
lane with `net` set (`FofPpCfg`, `tools/atp_cli/fof_split.c`) a small neural net
orders the weight queue instead (`src/fol/pri_net.c`, the net itself in
`pri_net_forward.c`).
Literal selection, ordering, simplifications and the age queue stay as they are.

Its main lane is `vamp-x-tgt-net`, `vamp-x-tgt` with ten selections by the net to
one by age. On first-order (FOF) input outside the effectively propositional
fragment it runs twice (`tools/atp_cli/tptp_portfolio.c`, seconds of a 15 s wall): for
0.25 s right after the first probe of the model search (`TPTP_OPEN_SLOTS`, up to 2,000
clauses), and later for longer. The later slot is 3 s in the table for small
inputs, 2 s in the one for large inputs
([casc_strategy.md](casc_strategy.md#first-order-inputs-fitted-slots)), and 3 s
after the model search below 12 clauses (`TPTP_NET_SLOTS`).

Five more lanes run under the same net for 0.6 s each, right after that later slot
(`TPTP_MORE_NET_SLOTS`): `vamp-pre0`, `vamp-lpo-n10`, `vs-ott+1002_10`, `vt-ott+1011_4:1` and
`vc-dis+1011_93`, with ten selections by the net to one by age. They keep their own literal
selection, ordering and simplifications, so they reach proofs that `vamp-x-tgt-net` does not.
Their 3 s come from the end of the schedule.

## The net

A clause is described by 122 numbers that do not name its symbols:

- its literals, equalities, weight, depth and variables;
- how often the problem uses its symbols, how many of them the goal has, and how many
  input clauses lie between them and the goal;
- the inference, the parents, and the derivation: its length, its depth, its distance
  from a goal clause;
- how many of its terms, symbol pairs and literals the inputs and the goal have too, and
  how many literals of the goal it could unify with;
- how many clauses of its shape came before, and how far the search is;
- the size and shape of the problem.

Each goes through log2(1 + x), then through hidden layers of 128 and 64 units to one
value (`cnf_px_all` in `src/fol/pri_net_more.c`, then `cnf_net`).

`cnf_net` in `src/fol/pri_net_forward.c` is written by thvm from the trained net, weights
included, and is not edited by hand ([export.md](../NN/export.md)). It needs no compiler, BLAS
or thvm tensor code when the prover runs. For a new net:

```bash
make py && DEV=cpu PYTHONPATH=py python tools/atp_enigma/clause_net.py NET.pnf src/fol/pri_net_forward.c
```

The net was trained on finished searches to rank the clauses of a proof above the others
that waited beside them. The searches came from a loop: search with the net so far, train
on the proofs found, keep the new net if it proves more. A problem that no other lane of
the portfolio proves counts five times. A clause is scored once, when it is stored. The
input clauses are scored again at the first selection, when all of them are in and the
goal's symbols are known.

A lane under the net cannot have split queues, which order clauses in several ways
at once, or limited resources, which discard clauses by the order the net
replaces.

## What it gains

Proved in 15 s on one core by the same portfolio without the lane, with the lane under the
first net (50 numbers, one layer of 32 units), and with it under this one, all three on the
same machine (TPTP v10.0.1, 56 runs side by side on 64 cores):

| Theorems | Without | First net | This net | This against the first |
| --- | --- | --- | --- | --- |
| 980 first-order theorems of TPTP | 666 | 681 | 694 | 18 gained, 5 lost |
| 1,000 theorems from the Mizar library | 538 | 564 | 587 | 25 gained, 2 lost |
| Both | 1,204 | 1,245 | 1,281 | 43 gained, 7 lost |

No problem of either set was used in training, nor any other version of one of the 980 or
another theorem from an article of the 1,000. Training did use other problems of the same
TPTP domains and other Mizar articles. In a trial with whole TPTP domains left out of
training most of the gain over the first net was lost, so on a subject new to the net
expect less than the table shows.

The strict checker accepts 1,279 of the 1,281 proofs and leaves two undecided. On 726
satisfiable first-order problems, three runs each, the portfolio gives 1,611 answers with
this net and 1,610 with the first.

It also finds proofs earlier: 1,046 of the 1,980 within 0.25 s, against 964 with the
first net and 918 without the lane.

The five further lanes were measured apart, against the portfolio with `vamp-x-tgt-net` alone.
On 1,485 other theorems from the Mizar library, 15 s on one core, it proves 893 instead of
871: 28 gained, all by one of the five, and 6 lost at the end of the schedule. The strict
checker accepts 891 and leaves two undecided. On 726 satisfiable problems it gives 544 answers
instead of 546. The gains come after 3 s, so proofs are not found earlier. On 702 theorems
that the portfolio misses the five prove 34 under the net and 7 at the same ratio with their
own clause weights.
On the 980 TPTP theorems of the table they gain 6 and lose 1 (`NUM470+2`, proved at 12.2 s without
them): run again, twice with each build, were the 60 that the portfolio proves after 0.5 s and the
9 it missed that the five prove alone.

Clausal (CNF) input does not use the lane: with the first net, 1,046 such problems gained
5 proofs and lost 4.

## Debugging

`THVM_TPTP_LANE=vamp-x-tgt-net` runs the lane alone over the whole wall, and
`net=1` puts any lane given as `THVM_TPTP_LANE=cfg:..` under the net.
`tests/atp/atp_inproc_net.sh` covers the lane and its proof under the strict
checker, `fol/pri-net` in `tests/atp/test_fol.c` the features.
