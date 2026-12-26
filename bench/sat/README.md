# The satisfiability solver against CaDiCaL and Kissat

`src/cdcl/` ([finite_models.md](../../docs/ATP/finite_models.md#the-solver))
is thvm's own CDCL (conflict-driven clause learning) solver. It takes its
algorithms from MiniSat, Glucose, CaDiCaL and Kissat, and links none of them:
the two last are opponents here, built from their own sources
([CaDiCaL](https://github.com/arminbiere/cadical),
[Kissat](https://github.com/arminbiere/kissat), both under the MIT license).

[dimacs.c](dimacs.c) puts the solver behind the competition's file format:

```bash
clang -std=c11 -O3 -o bin/dimacs bench/sat/dimacs.c -lm
bin/dimacs --time=10 problem.cnf      # exit status 10 satisfiable, 20 unsatisfiable
bin/dimacs --plain problem.cnf        # without the preprocessing of simp.c
```

It checks a model against the clauses it read before it claims one.

The instances that matter are the ones the prover meets: ground clause sets
of the finite model builder and of the effectively propositional lane that are
still open after 4096 conflicts, where the preprocessing starts.

## Results

Two samples from TPTP v10.0.1, 12 seconds per set on one core of an AMD EPYC
9255, eight runs at a time, clang 14 with `-O3`. *Training* are the 44 sets of
our model finder from 300 problems with models that competition samples leave
out; the solver was tuned on these. *Open* are 9 sets from problems that
Vampire's model finder solved and ours did not; they showed which techniques
were missing, so they are no fair test either.

| Solver | Training, 44 sets: satisfiable, unsatisfiable | Open, 9 sets |
| --- | --- | --- |
| thvm | 2, 28 | 1, 6 |
| CaDiCaL 3.1.1 | 2, 15 | 2, 6 |
| Kissat 4.0.5 | 2, 11 | 2, 6 |

No two solvers disagreed. One more training set (KLE171-10) takes ours 11.3 to
12 seconds, so it comes and goes between runs. Many of the training sets are
large and shallow, which favors a solver that starts plainly and preprocesses
late. On small, hard sets Kissat is ahead: on six shuffled copies of the
pigeonhole set of SYN914-1 after variable addition it takes 2 seconds each and
ours 3 to 4.
