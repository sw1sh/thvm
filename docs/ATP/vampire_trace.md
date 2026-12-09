# Aligning the clausal engine with Vampire's given-clause stream

How to compare the clausal engine (`src/fol/sat.c`) with Vampire 5.0.1
activation by activation.

## The two traces

Vampire prints each clause it activates with `--show_active on`; add
`--proof_extra free` for the age, weight, `wCS` (the weight the queue
sorts by), the number of selected literals and the goal flag. Run the
winning strategy of a `--mode casc` run alone through `--decode`, with the
instruction limit `:i=N` dropped from the string (a trace's printing
spends the budget):

```
vampire --decode '<strategy>' --show_active on --proof_extra free -p off PROBLEM.p
```

`THVM_FOL_TRACE_GIVEN=1` makes the clausal engine print its activations in
the same layout, on stderr, with the selected literals first, the AVATAR
guards after `<-`, the rule and parents, then
`{id,step,nSel,w,a,pri,goal}`. One configuration at a time:

```
THVM_FOL_TRACE_GIVEN=1 bin/FindProof --szs --wall=30 --fof-sup=3 --fof-sup-only=env --fol-sup=1 ... PROBLEM.p
```

## The aligner

`tools/vampire_align/align.py VAMPIRE_TRACE THVM_TRACE [--show N] [--json OUT]`
reads both and compares the clauses up to variable renaming and literal
order: each equality is oriented and the literals sorted by a key blind to
variable names, then the variables are renamed in order of first
occurrence. It reports:

- the matching prefix, and the prefix over which both activated the same
  multiset of clauses in any order;
- how many of Vampire's activated clauses thvm activated within as many
  steps, and the overlap of the two sets;
- inside the prefix, activations whose selected literals differ;
- the first divergence, with each side's metadata and where the other
  prover activated that clause.
