# Shortening equational proofs

There are three ways to shorten a proof of an equation.

* [During proof output](#during-proof-output) the prover shortens unit
  equality proofs as it writes them. This uses one solver call and the
  time that is left.
* [`TShortenProof`](#shortening-an-existing-proof) shortens a
  `ProofObject` in Wolfram Language or a [proof file](#files). It can call
  the prover again.
* The C program [`tools/atp_shorten.c`](#joint-sheffer-search) searches
  for short proofs that consist of single rewrites. It covers two
  single axioms for NAND.

## During proof output

Use `"ShortenProof" -> True` on a clausal method to shorten unit
equality proofs as the library writes them. For example, to compare
the number of formal records for the same problem, run

~~~wl
problem = "cnf(eq,axiom,f(X)=X).\ncnf(unused,axiom,g(a)=a).\ncnf(goal,negated_conjecture,f(f(f(a)))!=a).";
Table[
    With[{steps = TFindProof["TPTP" -> problem, "ProofSteps",
        Method -> {"Clausal", "ShortenProof" -> setting}, TimeConstraint -> 15]},
        If[ListQ[steps], Length[steps], steps]
    ],
    {setting, {False, True}}
]
~~~

This example gave 12 records with shortening off and 6 with it on.
The option changes proof output for one call. It leaves the portfolio
intact and uses the time left in the solve. The same setting works on
individual methods such as `"Superposition"` and `"GoalWeightedCompletion"`.
In a `"SearchSchedule"` put it inside each stage that should use it.
Some traces already have direct citations, and some proof formats have
no supported reductions. The two counts can therefore be equal.

Direct goal-weighted completion checks the clauses before encoding.
It can shorten a proof when each clause is one equality or disequality
of at most 256 symbols, including the relation. Mixed inputs retain the
original completion proof. For example, with `f(X) = X` the goal
`f(g(a)) != g(f(a))` closes by one simultaneous rewrite to
`g(a) != g(a)`. The goal cone filter still applies before proof output.

The default `Automatic` inherits `THVM_ATP_PROOF_SHORTEN`. Explicit
`False` disables shortening even if the environment requests it.
Neither setting changes the environment. With the Thousands of
Problems for Theorem Provers (TPTP) library under `$TPTP`, run

~~~sh
THVM_ATP_PROOF_SHORTEN=1 bin/FindProof --schedule --cores=1 --szs --wall=15 --proof \
  "$TPTP/Problems/LAT/LAT147-1.p" > proof.tstp
THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 bin/FindProof --szs --check proof.tstp
~~~

The wall budget includes proof construction. The second command replays
the result separately. With the variable unset the default keeps the
original proof format and search schedule. There is no second prover
invocation during shortening.

* For a direct use of a unit clause, the writer compares the parsed
  original with the clause while both are available. It can cite the
  original by name when the sign and both sides match up to reversal and
  a single variable renaming. An actual transformation, such as a new
  Skolem symbol or equality resolution with deletion, keeps its derivation.
* Completion redirects pure renamings and orientations to their earlier
  sources. While reconstructing the simplifications between two trace
  entries, the writer applies the same shortest-path search as clausal
  forward demodulation. It chooses the path before emitting any rule
  proofs. For example, `f(X) = X` can turn `f(f(a)) = f(a)` into
  `f(a) = a` by rewriting both sides once. Simplifying `f(f(a))` all
  the way to `a` still takes two nested rewrites. The final rewrite
  uses the result's name. A substitution that specializes the equation
  keeps its own row. Replay uses the original trace indices throughout.
* For a closing disequality the writer looks for a common term
  minimizing the sum of the two prefix lengths. In
  `f(f(a)) != f(a)`, rewriting the left once suffices, even if both
  sides were normalized to `a`. The writer preserves the order of
  the retained steps, then applies the same path search to their
  equation pairs. It keeps the original chain for a split rewrite,
  a missing citation or a discontinuity on either side.
* On both kinds of completion chain, the writer can reorder independent
  rewrites. It projects the retained steps onto the left and right
  sides and finds a longest common subsequence of their rule citations.
  For example, suppose `f(X) = X`, `g(a) = a` and `h(a) = a`. Reducing
  `f(g(a)) != f(h(a))` one side at a time takes four links. Pairing
  the two uses of the first rule gives `g(a) != h(a)`, then two links
  suffice to reach `a != a`. Each proposed link must pass the native
  demodulation matcher, including the one-sided steps in the new order.
  Two uses in opposite directions cannot be paired solely on the
  strength of a shared citation. Only a strictly shorter checked path
  replaces the previous one.
* After writing a completion proof in memory, the writer counts uses
  of each named equation in the actual certificate. It visits the rows
  backwards, trying up to 15 ancestors of each row. A specialization of
  an earlier equation can cite it directly with `instantiate`. A rewrite
  can cite an earlier pair of equations if the native matcher verifies
  it. Before calling the matcher the writer checks the sizes of
  both rule faces against the source and result in each orientation.
  At least one side must have space for a rewrite. A side that cannot
  change must still fit a substitution instance of its source.
  For example, from `f(X) = X` and `f(a) = f(b)` it can derive
  `a = b` directly and drop `a = f(b)` when no other row needs it.
  It accepts a change only when it removes the last use of at least one
  derived parent without increasing the number of rewrite records.
  The last use can release another parent in turn. When a change
  makes an earlier equation easier to reach or a citation unique,
  the writer revisits affected descendants. At most eight backwards
  scans share the same deadline. An earlier equation can also resolve
  a disequality directly when one substitution gives both sides.
  A needed equation stays available across all goals.
* [Order proofs](lattice_trace.md) can skip several rewrites when an
  earlier equation justifies a direct step. They also omit a separate
  instantiation of the equation being rewritten when the same
  substitution works across both sides of the result, including
  overlaps at a nonvariable position in the general equation.
  The writer reuses completion's reference counts and searches up to
  19 ancestors for a direct instance or an input rule. A single input
  rule can replace two different rules applied separately to the two
  sides. After at most eight scans, one more lets a rewrite cite a
  single general equation even if no row drops out. Doing this earlier
  could keep a parent that another change would have released.
  Afterward, callers of a newly specialized rule cite its general
  equation. All order passes share 12 ms, or a tenth of the time left
  for output if that is less.
* [Detachment](detachment.md) cites a general fact in place of its
  instance when the occurrence being rewritten determines the instance.
* For clausal forward demodulation, the writer tests whether a parent
  of the generating superposition or demodulation reaches the stored
  conclusion directly. It can apply the other parent or a unit rule
  cited by that chain. Otherwise it finds a shortest subsequence of
  the intervening unit equalities under the checker's demodulation
  matcher. The writer then tries to combine the generating inference
  and the longest possible prefix of that subsequence into one step.
  It considers only the original parents and rules that survived the
  first pass, since a discarded rule can bring its entire derivation
  back into the proof. One link can rewrite several
  disjoint occurrences with separate instances of the same rule.
  The source variables share one substitution across the entire equation.
  The writer selects the links before requesting their parents.

The demodulation search skips conditional clauses, guarded rules, typed
equalities and chains over 32 links or equations over 256 symbols.
Completion also skips a path if obtaining a rule would require
decoding additional packed trace entries outside the equation cache. It
shares a 10 ms limit across the proof and spends at most a tenth of the
remaining front-end budget after reserving 2 ms for emission. If the
budget expires during a chain, that chain keeps every original link.
The backwards pass shares this budget. It skips existential goals,
captures over 2 MiB or 4,095 marked rows, and proofs whose terms moved
during collection. It leaves the captured proof intact if it cannot
read the record boundaries or references. Once time runs out it only
finishes removing rows whose last reference has already gone.

Count total formula records and individual two-parent `rw` inferences
separately. Removing a conversion or orientation changes only the former.
Clausal proofs use the separate inference name `demodulation`.

### Single-core timing comparison

We ran the LibraryLink clausal portfolio on 1,180 unit equality
problems from TPTP 10.0.0, with and without shortening. Each pair ran
on one pinned core. We alternated which setting ran first, measured
through proof output and process exit, then checked both proofs
separately by strict native replay with prover fallback disabled.

For a 15-second process limit, the paired run reserved 250 ms for
startup and shutdown. It passed 14.75 seconds to the C entry point,
equivalent to `TimeConstraint -> 14.75`. All 2,360 attempts, including
unsuccessful ones, exited within 15 seconds. The proof size totals
cover the 1,045 problems verified with both settings. The run includes
the order writer's search for earlier input rules.

| Metric with a 250 ms reserve | Off | On |
| --- | ---: | ---: |
| Verified within 15 seconds | 1046 | 1049 |
| Unique to the setting | 1 | 4 |
| Formula records | 217168 | 145090 |
| Inference records | 207668 | 135682 |
| Rewrite records (`rw`) | 98014 | 78022 |
| Proof body bytes | 48024689 | 33929067 |
| Longest process, including failures (seconds) | 14.895 | 14.858 |

The total number of formula records fell by 33.2% and the number
of two-parent rewrite records by 20.4%. Of the common successes,
1,022 proofs shrank, 20 grew and three tied. The median paired time
difference was +0.206 ms and the 95th percentile was +29.276 ms.
Across all 1,180 attempts the elapsed times summed to 2,561.4 and
2,529.3 seconds respectively. That sum includes unsuccessful searches.

The 192 order proofs all shrank, from 109,207 to 64,495 records in
total. Their rewrite count fell from 76,236 to 56,909, with 175
decreases and 17 ties. The median time difference was +0.798 ms
and the 95th percentile was +2.487 ms. With shortening disabled, all
192 order certificates were byte-identical to their counterparts
before this change.

In three more paired runs on the 29 cases that grew on either measure
or succeeded on one setting, all 174 processes stayed within 15 seconds.
All 20 increases in formula records reversed at least once. Three of
the six increases in rewrite count reversed and the other three tied
on at least one rerun. Both settings later solved each of the five
cases that only one had solved initially. The reserve is an empirical
setting for this worker. It does not impose a hard deadline on other
machines.

Before the order writer reused completion's citation search, a run
with the same reserve had 1,053 common successes. Formula records fell
from 220,055 to 158,715 and rewrites from 98,367 to 87,675.

An earlier run before the extra completion passes had 1,052 common
successes, with 217,636 formula records reduced to 156,591 and 98,512
rewrite records reduced to 87,520. Search can pick a different proof
between runs. To isolate changes in the writer, compare projections
from the same derivation as well as end-to-end timings.

#### Comparison without the reserve

The earlier build also ran with a full 15 seconds for the solver. Using
the opposite order in each pair produced 1,054 checked proofs with
shortening off and 1,055 with it on, including one success unique to
off and two unique to on. No success ran late or failed replay.
A solver limit of 15 seconds left no time for process shutdown on
timeout. Of the attempts without a proof, 125 with shortening off
and 124 with it on exceeded 15 seconds through exit. The longest
times including unsuccessful attempts were 15.128 and 15.110
seconds respectively.

| Metric on the 1,053 common successes | Off | On |
| --- | ---: | ---: |
| Formula records | 218412 | 157007 |
| Inference records | 208797 | 147423 |
| Rewrite records (`rw`) | 97969 | 87706 |
| Proof body bytes | 48270587 | 36586741 |
| Longest solve including emission (seconds) | 14.625 | 14.882 |

With shortening enabled, 1,035 proofs used fewer formula records, 16
used more and two tied. The median paired time difference was +0.114 ms
and the 95th percentile was +20.053 ms. Of the proofs that changed in
`rw` count, 251 used fewer and ten used more. A change of solver path
can also change the kinds of records in the result.

The 25 cases that grew on either measure or succeeded on only one
setting each ran three more times in pairs. All 16 increases in total
records and seven of the ten increases in `rw` reversed on at least
one rerun. The other three rewrite counts tied on a rerun. One of
the three one-sided cases subsequently succeeded with both settings
in the same pair. These runs measure the whole
pipeline, including variation in the proof found by the solver. For
the effect on an identical proof, compare the individual passes below.

#### Comparing identical order traces

For each of 192 order problems, a separate comparison saved the live
trace before the first order pass and wrote three proofs from that
same trace. All three kept the same input conversion and the same
verified original unit clauses. The first column skips only the
order passes. The middle column runs endpoint search and host folding.
The last column adds the search for earlier input rules and repeats
endpoint search if time remains. Each shortening setting shared its
own 3 ms allowance across all its passes, the limit at the time.

| Total over 192 traces | No order passes | Previous passes | With ancestor search |
| --- | ---: | ---: | ---: |
| Formula records | 102331 | 75231 | 63656 |
| Two-parent rewrites | 76236 | 66472 | 56257 |
| Instantiations | 23577 | 6254 | 4949 |
| Median shortening time (ms) | 0.000 | 0.301 | 0.810 |

Compared with the previous passes, 167 proofs shrank on both
measures and 25 tied. Formula records fell by 11,575 and rewrites
by 10,215. The time limit stops new matches. Finishing the current
match, dropping unused rows and freeing storage can take the measured
time past 3 ms. All 576 proofs passed strict native replay and the
[order trace checks](../../tests/atp/check_order_trace.sh) for
reachability, parent order and redundant rule instances.

A later comparison raised the limit to 12 ms and the number of scans
from two to eight, then added the final scan for single citations.
Each column again starts from the same 192 saved traces.

| Total over 192 traces | 3 ms, two scans | 12 ms, two scans | Current |
| --- | ---: | ---: | ---: |
| Formula records | 62415 | 59197 | 58892 |
| Two-parent rewrites | 56904 | 54341 | 54008 |
| Proofs shorter than in the first column | | 28 | 54 |
| Proofs longer than in the first column | | 0 | 0 |
| Median shortening time (ms) | 1.088 | 0.827 | 1.221 |
| 95th percentile (ms) | 3.040 | 6.583 | 8.316 |

The longer limit alone saves 3,218 of the 3,523 records, in 28 proofs.
The extra scans raise the number of shorter proofs to 54. Searching 63
ancestors in place of 19 shortened 96 proofs but made four longer, so
the writer keeps 19. The columns were written in this order each time,
so the medians are only a rough comparison. All 768 proofs from the
three columns and that trial passed the same replay and trace checks.

In separate runs of the old and new programs on the same 192 problems,
formula records fell from 64,503 to 61,156 and rewrites from 57,048 to
53,834. There 51 proofs shrank and none grew.
With shortening off, all 192 outputs matched byte for byte in three
repeats.

#### Comparing identical completion states

To isolate the closing disequality pass, a separate comparison wrote
two proofs from each live completion state with the earlier shortening
passes enabled in both. Of 131 problems, 121 produced a matched pair
of single-goal, uncurried certificates. Both versions of every pair
passed strict replay. The new pass shortened 17 proofs and tied 104.
It reduced the total from 4,868 to 4,838 rewrite records and from
11,968 to 11,938 formula records. Median paired emission time increased
by 0.066 ms. These timings exclude search and replay.

A separate run on the same 131 inputs compared alignment with the
previous shortening passes enabled in both writers. The diagnostic
build wrote both versions from the same state on 123 inputs. Of these,
39 used fewer rewrites and 84 tied. Total rewrite records fell from
4,943 to 4,805 and formula records from 12,259 to 12,121. The median
change in emission time was +0.068 ms and the 95th percentile was
+0.331 ms. All 131 primary outputs and all 123 companion outputs passed
strict native replay. The other eight inputs contributed no pair to
the length or time comparison.

To measure the backwards pass alone, a diagnostic build saved the
completion proof immediately before pruning and checked it separately
from the actual output. All 131 final proofs passed strict native
replay. Of these, 125 also had a checked single-goal, uncurried
certificate before pruning. On those pairs 109 proofs shrank, 16 tied
and none grew. Formula records fell from 12,620 to 11,851, including
a drop from 5,035 to 4,514 two-parent `rw` records. The final pass,
including the copy to the output stream, took 0.445 ms at the median
and 3.101 ms at the 95th percentile. A direct resolution still uses
an equation once. A reduction in `rw` records alone does not measure
the change in single-position rewrites.

To isolate the retries, a second diagnostic build captured the exact
first pass inside each run. All 131 final proofs and 123 first-pass
companions passed strict replay. Within the same 10 ms budget the
retries shortened four proofs, tied 119 and lengthened none. The
paired totals fell from 11,455 to 11,446 formula records and from
4,328 to 4,325 rewrite records. The additional scans took 0.064 ms
at the median and 1.179 ms at the 95th percentile. A comparison
between separate runs with matching input proofs instead showed 15
more rows across 121 pairs. Time spent before the first scan finishes
affects what fits in the budget.

With the size test enabled, all 123 saved states produced identical
certificates to the unfiltered matcher when both ran to completion.
In a fresh run under the normal deadline, 119 inputs had byte-identical
pre-pruning proofs to the preceding unfiltered run. Of these, 14 shrank
and 105 tied, reducing 10,326 rows to 10,221. Across the new run all
131 final proofs and 123 companions passed strict replay. On those
123 pairs the full backwards pass reduced formula records from 11,921
to 11,066 and rewrite records from 4,595 to 4,026. Median pass time
was 0.481 ms and the 95th percentile was 2.923 ms.

## Shortening an existing proof

Load the THVMLink automated theorem proving package. The simplifier runs in
Wolfram Language. File searches call THVMLink's C prover in the kernel
through LibraryLink. No CASC executable or process configuration is
needed. With `TimeConstraint -> 0`, an existing completion proof can
also be replayed and shortened entirely in Wolfram Language.

~~~wl
Needs["WolframInstitute`THVMLink`ATP`"]
p = FindEquationalProof[a == c, {a == b, b == c}];
TShortenProof[p]
~~~

The object form accepts equational ProofObjects with axiom, hypothesis,
critical pair, substitution and conclusion rows. It replays the input,
compares equations up to variable renaming and side reversal within
each hypothesis or unconditional derivation, and redirects duplicate
citations with the corresponding orientation. It visits axiom rows
first so even a late axiom can replace a derived lemma. It compares the result
against dropping unused parents alone, since an earlier proof of the
same equation can require more work.
It keeps the original axioms, targets and hypotheses. The kernel verifier
(where available) and the paclet replay must accept the result. If no
verified reduction is found the original object is returned.

The object form takes its endpoints from the verified hypothesis rows.
For a universal target, its formal letters act as fixed terms during
search. The candidate must still verify against the quantified target.
The shortener first uses `FindShortestPath`
on the graph of terms and subterms in the axioms, goals and verified
ground proof rows. It reuses the Knuth-Bendix axiom parser to match
universally quantified equations against these terms. An intermediate
statement supplies terms only in the first pass, which uses axiom edges. Edges
record an axiom rewrite and its position, so a path can mix root and
nested rewrites. If a new term is one rewrite away from two or more
distinct sides of ground axioms, goals or proof rows, the graph
includes the steps connecting them through that term. For up to five
goals without a graph path of three steps or fewer, the object pass
can also expand first steps even if they already meet an unrelated
sample or occur inside one. Such terms have yet to act as roots.
The pass divides a budget of 128 additional terms of at most 128 leaves evenly among
the distinct endpoints. With quantified rules or new ground edits, it rebuilds
the graph using these terms as additional roots. Two steps from
each side can then meet. If a goal still needs more than five steps,
the search spends any remaining slots on neighbors of those first
steps. Fill spare first-step slots with adjacent terms already
present as roots, without duplicating them in the samples or
charging them against the next expansion's budget. If all first
steps already exist, reuse the graph for the second expansion. This
lets the next expansion continue through a known intermediate
statement. Spend any unused second-step slots on neighbors of
up to 64 interior vertices of the current shortest paths, skipping
the first and last two vertices of each. Interleave the neighbors
so each vertex gets a first choice before another gets a second.
This can shorten a detour
without changing its prefix or suffix. A final rebuild can join three steps from each side without
raising the 128-term limit. The search indexes unmatched edits once
by their source term. Shared terms already have graph edges.
The lemma mining pass uses the original
graph only.
For terms with the same head, it also checks paths
between corresponding arguments. This can introduce intermediate
terms outside the graph. It keeps the shorter complete route and
reuses the FindProof chain and dataset builders to reconstruct it.
If the next rewrite cannot be matched from the left, the builder
tries the remaining steps backwards from the right. This lets a
rule erase an argument without having to guess it in reverse.
If that reconstruction fails, try moving forward steps ahead of
deferred reverse steps on disjoint branches. A step at the same
position, an ancestor or a descendant cannot cross a deferred step.
Index deferred positions and their prefixes so each check follows
only the current position's path through the term.
Replay the reordered proof with its original citation constraints
and check that both sides meet. Pair the first blocked step with
each of the next three, farthest first. If their positions are
nested, look for the inner subterm in the outer
rewrite's result. Try up to eight occurrences, including the root.
Apply the inner change at that new position, exchange the two
citations and omit the intervening steps. This can replace several
edits to repeated arguments with one edit after a contraction.
Replay the entire chain once per candidate. Reject unchanged terms
and paths that fail replay. Even if the original chain replays,
try up to eight shorter replacements of four or three steps by
two. Scan the last 64 endpoints right to left and continue in the
unchanged prefix after a successful replacement. Charge the shared
budget only for actual replays. If the first matching occurrence
is a fixed argument, later copies can still be tried.
If replay still fails, use the
citation position search to retry enclosing and nested sites once,
keeping any selected rule IDs. Budget at most 8192 rule checks
across both directions for this retry. If needed, build a directed graph
with a forward and a reverse copy of each term. A path crosses once
between copies at the meeting term. Only directions recognized by
the existing rule matcher are available on each side. For small
graphs check alternate citation positions in both directions under
the same 8192-check bound, retaining at least the recorded position
for every edge on larger graphs. Apply the same
directed search recursively under matching heads. This can recover
a valid argument path when a shorter undirected path would require
guessing an erased variable.
If only some goals have paths, the shortener restores their original
hypothesis indices and checks the combined proof with the other
conclusions preserved.

The object graph can sample intermediate terms by carrying up to four
bindings through equations with one side containing all variables.
It matches the goal first, then ground statements from the proof,
then ground premises outside the proof.
It admits up to 128 new terms of at most 128 leaves each. These samples
only supply vertices. The original rule matcher must still justify each
edge, and the proof is checked against the original axioms.
For up to five goals the object search also uses the endpoint
selection described below to connect nearby function applications.
It lifts graph paths through matching arguments and records each
rewrite position in the original terms. This pass admits up to 128
intermediate terms of at most 128 leaves each, including steps
that instantiate a quantified equation inside several functions.
If several axioms justify the same steps, the first graph pass
can also reduce the number of cited axioms. It matches each changed
subterm against both rule orientations, including enclosing positions
and deeper positions along a single changed argument. It checks at
most 8192 combinations of steps, positions and rules. It removes an
axiom when another can justify every step it covers in either direction.
For identical coverage the earlier axiom wins.
The existing satisfiability search
selects a common set of axioms across the solved goals, with up to
24 optional axioms and 64 models. If that search cannot finish,
the shortener splits independent citation choices using the same
component solver as the file search. It tries up to 256 assignments
in total across the components. The terms stay fixed. Each selected
citation carries its own rewrite position into pruning and replay.

A second graph pass can reuse critical pairs and substitution lemmas
whose input chain starts at an axiom or critical pair. It excludes
hypothesis-dependent steps. It adds unused input axioms to the search
and can declare missing pattern variables in the candidate dataset
when their names do not already occur in the original proof rows.
Any used axiom gets an explicit row checked against the original list.
The existing variable normalization lets
it match quantified equations with the same variable order on both
sides, counting different ground instances of a pattern together.
Both interfaces also try the consistent permutations described below
when the order changes for at most three variables.
For nested steps that cite the same rule more than once, the search
uses the recorded side, orientation and position to extract the changed
subterms. For terms that each occur at least twice across those pairs
and the goals,
`FindShortestPath` also finds chains of equations connecting them.
Both interfaces count repeated terms and pattern matches before
building the graph for shared lemmas. For the first five targets each
interface collects up to five distinct pairs of differing terms.
It keeps compound terms when both occur in the equation graph and
otherwise descends through matching function symbols. Pairs that can
share edges enter the joint ground search described below, two at
a time. Equations preserving their variables also participate through
their normalized patterns. Up to eight matches per term supply bindings.
The two ends of each route must agree on those bindings, but two routes
can instantiate the common equation differently.
The endpoints of a profitable shared segment
become candidates even when they are absent from both goals.
When the inference totals tie, the miner also considers a common
segment of two or more edges. Sharing it can save axiom rows.
Among tied routes it prefers the longest common segment. Multiplying
the costs by the vertex count and subtracting one per shared edge
keeps that preference smaller than a single unit of path cost.
The checked candidate must still improve the full score.
For file proofs this includes segments supported entirely by unused
equations. The graph search still charges their derivations and the
file checker replays every use.
The shorteners skip the shared lemma graph when
fewer than two distinct candidates remain.
It drops components containing fewer than two repeated vertices
before choosing the 32 most frequent remaining vertices. The shortener
starts at a proved equation on the path and rewrites both sides
outward to derive a reusable lemma. A rule that drops variables
constrains the starting point. Each subsequent rewrite must obtain
all replacement variables from its matched side. If no starting
equation permits both directions, the search can take a longer
route. The directed graph follows rewrites backwards, crosses
one proved equation, then follows rewrites forwards. Paths with a common
start share one shortest path tree from `FindShortestPath[graph, start, All]`.
A rewrite can occur inside an argument. Overlapping paths reuse
existing substitution rows in either direction.
The miner processes shorter paths first. On paths of up to 12 vertices,
it looks for the longest already proved subpath that can be extended
outward legally. Ties favor endpoints repeated in the goals. This lets
two longer derivations cite the same interior lemma. Longer paths keep
the linear scan for a single proved edge.
The dataset builder temporarily treats
these equations as rules, then the shortener
redirects citations to their original proved rows and prunes unused
parents. Each retained derivation contributes once to the score.
Replay uses the original axiom list.
When the proof already contains unconditional lemmas, the shortener
also mines repeated paths using only the original axioms. It tries
the new derivations first when resolving duplicate citations and
keeps the result only if the whole proof improves and verifies.
This replacement also works when the graph cannot connect any goal
endpoints, since the original proof supplies the conclusion steps.
With at least two reusable lemmas and at most 512 relevant rewrite edges,
the object search also tries the dependency costs used by the file
search below. It adds the intermediate terms from both sides of each
ordinary route so that rewrites inside arguments remain available
at the outer level. It counts only components containing both endpoints of
a nontrivial goal. A temporary vertex connecting each endpoint pair
turns every simple route into a cycle. `KVertexConnectedComponents`
identifies the blocks containing these temporary vertices. This drops
dead ends and cycles attached at a single vertex. Only original
rewrite edges enter the search. Repeated rewrites of the same subterm
pair share rule lookups across contexts. The weighted search also
compares citations at alternate positions under the directed graph's
site budget. An enclosing axiom may avoid a nested lemma and its
dependencies. When the first matching rule
in a direction is derived, the search also considers later matches.
The chain builder checks each selected citation in both orientations
as needed so a more expensive earlier match cannot replace it.
It assigns two units to a critical pair and one to a
substitution, sharing each unit across all uses. The same chain builder
reconstructs the weighted route. Only a verified improvement can replace
the first result. The ordinary route is checked and saved before
weighted matching begins, so reaching the time limit during that
extra search preserves any earlier improvement. On joint goals the
shortener also tries mixing the ordinary and weighted conclusions
before choosing the result. For two to five solved goals it runs the
same shortest path search again, discounting the lemma rows already
used by the other weighted routes. The final comparison charges the
full cost of every surviving row once.
Both graph passes together get up to a quarter of the search budget. The remaining
time goes to the portfolio.

For ground equalities with only root rewrites, the object search can
stop when both score components attain their lower bounds. It uses
the same independent groups, joint two-pair search and shared tree
segments as the file interface below.
The same calculation descends through a common outer function when
no axiom can rewrite its head. For independent pairs, the sum of the
distinct pair distances bounds the number of axiom rows. Each repeated
or reversed copy adds one rewrite. A group of two overlapping routes
can save at most one axiom row relative to its optimal inference count.
For a common tree segment used k times the corresponding saving is k - 1.
If the segment split misses this bound, the object search can still
certify a proof found by the general miner. In a forest it counts
distinct required edges and connects paths that use the same edge.
Each connected group of n paths needs at least n - 1 additional uses.
Touching at a vertex alone does not connect two paths.
At this inference bound every step costs one unit, since critical
pairs would cost two. The row bound includes these steps, the axiom
rows and one hypothesis per goal.
For flat universally quantified equations, the object search uses the
same argument alignment as the file search. It distinguishes functions
by symbol and arity, aligns the slots before comparing nested terms,
and counts changes of function symbol on the resulting paths.
Equalities between constant symbols participate as changes of
zero-argument symbols. The file search's reachability test starts
from the symbols of every goal before argument alignment. Unrelated
rules can then be omitted from this calculation. A reachable rule
with missing or duplicated variables, a conflicting permutation or
a mismatch in term shape disables this bound.
For a universally quantified goal the projection treats its bound
variables as rigid symbols. A constant with the same name in an
axiom cannot rewrite one of those symbols.
Numeric and string literals get separate local identifiers so an
uppercase string cannot be interpreted as a pattern variable.
When only ground premises remain after reachability filtering, the
object search retries the ground overlap test on that subset.
An unreachable function application containing a relevant constant
then leaves the bound available.

The portfolio asks FindProof to reprove the original goals.
It uses the existing axiom-usage analysis to place unused axioms
first, since a late axiom can simplify away during intake. The normal
FindProof portfolio stops at the first successful proof. For shortening,
the same dispatcher passes each candidate to the shortener, which replays
its dataset against the original goals and axioms and retains the lowest
score. If a checked candidate supplies new unconditional lemmas or
different repeated nested rewrites, the graph search tries to reuse them
within a quarter of the remaining time. It compares both up to renaming
and reversal, preserving the number of occurrences for nested rewrites.
The comparison uses the normalized statements collected during
dependency traversal.
The score counts each critical pair twice, each substitution and
conclusion once, and breaks ties by dataset length. Search stops early
at one conclusion per goal with no intervening inferences. If the
input already meets this bound but cites multiple axioms,
it still gets one graph pass to reduce the
number of citations. This does not start the portfolio.

For up to five goals, the shortener scores every mixed assignment of
conclusions from the incumbent and a new portfolio proof. This costs
at most 30 combinations per pair of complete proofs. Partial ground
results also allow replacing all reachable goals together. More than
five candidate conclusions trigger a greedy pass that first tries
single conclusions, then groups that share an axiom or lemma in
either proof. It tries at most one group per candidate conclusion.
It also uses `FindMaximumFlow` to choose a joint assignment. The
minimum cut charges each row in either proof once when any chosen
conclusion needs it. A reverse pass propagates conclusion bits to
parents. A separate bit excludes rows that fixed conclusions already
require. Row counts break ties in rewrite cost. This
estimate precedes alias resolution across the two proofs, so the
shortener still compares the reconstructed result with the greedy one.
All combinations preserve hypothesis indices,
give imported rows fresh identifiers and drop superseded paths before
merging shared dependencies. Only improvements need full replay, and
every accepted combination must verify against the original problem.

~~~wl
TShortenProof[p, Method -> "AllPresets", TimeConstraint -> 30]
~~~

`Method -> Automatic` uses the structure-aware schedule. `"Portfolio"`
uses the fixed schedule and `"AllPresets"` tries the Waldmeister,
VampireUEQ, Twee and EProver configurations in the C engine.
`TimeConstraint` gives the object portfolio a shared search budget in
seconds (default 5). Verification and reconstruction can add wall time.
Zero selects pruning alone for objects. `Method` applies to objects only.
The result is the best verified candidate found within the search,
with no guarantee of global minimality.

## Files

~~~wl
TShortenProof[File["input.p"], File["derivation"]]
TShortenProof[File["derivation"], File["short.tstp"],
    "Hints" -> {File["other.tstp"]}, "TermLimit" -> 9, "StateLimit" -> 80000]
~~~

The format is determined by content. A .proof file is a text derivation
in the Thousands of Solutions from Theorem Provers (TSTP) format.
For a Thousands of Problems for Theorem Provers (TPTP) problem the first
call uses in-process completion without goal weighting, premise
selection or limited resource strategy, with a 30 second wall limit.
If the search fails or its certificate fails replay, the additional library configurations below
can supply the initial proof instead. This uses the extra search budget
once and keeps the lowest scoring strictly checked certificate.
Other checked fallback certificates with the same goal and permitted
premises contribute alternative paths on the first pass. With
zero budget the original failure is returned. For plain CNF problems
the search also considers unit equality axioms
that FindProof omitted from the first certificate. The output cites
the original problem for any newly used premise. This step uses the
paclet's record parser, accepts indented records and parentheses around
unit equations, and skips block comments and complex filenames.
For unquoted problems it separates adjacent CNF records on a line.
It ignores percent and block comments and normalizes whitespace around
CNF delimiters before calling the library. It recognizes proofs by
top-level annotations, so ordinary terms may use function names such
as `file` and `inference`.
An existing TSTP proof supplies only its verified axiom rows.
On the second pass with more than two inferences remaining, the
shortener passes those equations and the ground goal to the library as
text. If some axioms are outside the conclusion's ancestry and
at least half a second is available, an unweighted trial gets a fifth of
the budget to try just those premises. If the trial fails and at least
half a second remains, the shortener scans the checked chain for a
proper segment of at least three rewrites. It prefers the first segment
where both endpoints match unused rules in a differing argument or
at a rewritable outer function. When every unused rule has fixed
symbols on both sides, the search also checks that the two root
symbols belong to the same connected component of the rule graph.
A variable alone on either side disables this filter.
If no proper segment qualifies, it can retry the whole goal when
both endpoints match and the selection below added premises.
Otherwise it falls back to matches in unchanged arguments.
The segment trial also admits previously cited
axioms along paths between nested terms of the unused premises.
It uses the same block decomposition with one auxiliary vertex for
all those terms. This keeps intermediate equations that can connect
different arguments of a quantified rule and excludes side branches.
The existing instance sampler can add up to 128 new terms to this
selection graph. The interior rewrite matcher also joins known
ground terms when a cited equation changes a nested argument.
It considers up to 128 new meeting terms and keeps those reached
from two different known terms. The block filter first connects
immediate arguments. It considers deeper subterms if that fails,
to avoid detours through the contents of an argument.
The native prover receives the original quantified
equations. Segment selection and premise selection each get at most
one fifth of the time remaining when they start. If premise selection
runs out of time, the trial uses only the unused premises.
The same native method gets one fifth of the
remaining budget. Only checked steps from that subgoal
can enter the original proof graph. The regular portfolio uses
the remainder on all the equations. Only checked steps are imported.
The rebuilt certificate uses the original file citations. Temporary
subproblems and their proofs remain in memory.

On the second pass over a TPTP problem, if more than two inferences
remain, the same unused-premise trial can also use original equations
missing from the certificate. The library portfolio tries unweighted
completion, goal weighting without a required goal cone, a second
weighting mode with the cone enabled and the default in-process TPTP
portfolio. All four trials share the remaining budget. Additional
trials, including the premise and segment searches, request native
shortening for that call. The initial attempt keeps its original
setting so the starting proof remains available for comparison.

The default schedule can finish by clausal demodulation before
completion runs. For a proof by unit demodulation or superposition,
the file shortener maps the positive units and the single disequality
chain into the completion layout. It accepts both equality resolution
of a reflexive disequality and direct resolution with an earlier unit.
A direct file citation retains the original clause name, which must
match the named premise or goal on replay. The same overlap and
rewrite checks apply to the converted steps. Only verified proofs
of the requested goal or segment using permitted premises supply alternate paths.
Trace comparison includes the axiom assigned to each label, so
identical rewrite sequences with different citations remain available.
The shortener also compares the complete native certificates against
the rebuilt proof, since merging traces can assign an expensive first
derivation to a shared equation. Each improvement must pass strict
replay before it replaces the incumbent. If an optional candidate
fails replay, the next cheaper-than-incumbent certificate gets a
chance. Input and final replay checks remain mandatory.
This search never follows a TSTP file citation to launch a prover.

The embedded prover names its text input `input`. The shortener replaces
its equality conversion chains with direct file citations and checks
every leaf against the original problem up to renaming and symmetry.
The Wolfram verifier uses the paclet's unifier with disjoint parent
variables and a fixed conclusion. One substitution must establish a
critical overlap and its result together. A rewrite can use several
instances of the same directed equality at disjoint positions on
either side. They must agree on one substitution for the source
clause. Nested changes need separate steps. Replay reads the cited
problem for validation only.

The supported fragment is one or more positive unit equality axioms and
one ground disequality in CNF, ordinary unquoted symbols and FindProof's completion
derivation layout (numbered axiom rows, cp/rw/orient/instantiate
rows, goal_0 and a rewrite chain). The last disequality must either
have identical sides or be a direct instance of the positive equation
cited by the final resolution. The shortener preserves the
file citations on the input axioms, including those interleaved with
derived equations. Arbitrary clausal refutations are unsupported.
Keep the problem at the path in the file records. Choose a fresh output
beside the input. Failures return Failure. Successful results give Before,
After, Improvements and Output. Both scores count each critical pair,
substitution or rewrite once. Direct resolution counts once for the
final use of its equation, just like a root rewrite followed by trivial
inequality removal. A critical pair can require two explicit replacements.
At equal inference count, the search prefers fewer critical pairs,
then fewer lines. Shared critical pairs contribute once to the score.

| Option | Default | Meaning |
| --- | ---: | --- |
| "Hints" | {} | Verified derivations using only the source proof's axioms |
| MaxIterations | 3 | Feedback passes |
| TimeConstraint | 5 | Seconds for additional FindProof runs on problems or checked traces, zero to disable |
| "SearchDepth" | 5 | Rewrites from each endpoint |
| "TermLimit" | 7 | Applications per new goal term |
| "StateLimit" | 25000 | Terms per endpoint |

The first pass matches hint premises by equation up to symmetry and
variable renaming, independent of the source labels. It rejects a hint
that adds a premise. It pools hint lemmas using the same equivalence.
If all equations are ground and no nontrivial axiom side occurs
strictly inside a goal or nontrivial axiom side, every rewrite from
either endpoint stays at the root. This includes constant equalities.
The same test applies inside a common function context when no axiom
can rewrite those outer function symbols. If several arguments differ,
their distances add when each pair belongs to a separate connected
component of the axiom graph. Up to 16 distinct pairs in shared
components also use the existing path block decomposition to check
whether any simple routes for two pairs can share an edge. Disjoint
routes require separate axiom leaves even if they meet at a vertex.
The shortener groups argument pairs by possible edge sharing and
solves each group separately. This allows a joint search for two
arguments even when other arguments use the same connected component.
Repeated copies of the same pair, including reversed copies,
can share one derived equation. For distance d and k copies, deriving
the equation takes d - 1 rewrites and applying it takes k. This bound
is tight because projecting the chain onto one copy still needs at
least d inferences, and each other copy needs its own rewrite in the
goal chain. The writer restores the full context on every step.
The same graph method covers quantified equations that change only
the function symbol and keep distinct variable arguments in order,
such as `f(X,Y) = g(X,Y)`. Constant equations may accompany them.
Each rewrite changes one symbol and preserves the tree shape.
The shortener projects each differing position onto its own pair
of symbols of the same arity. Nested positions can share a derived
equation even when their arguments differ.
For permutations, a graph connects argument positions occupied by
the same variable on opposite sides of a rule. If no component
contains two positions of one symbol, the component order gives
consistent argument orders throughout the graph. The search uses
these orders internally and applies the inverse permutations to
each proof step and derived equation before replay. Conflicting
cycles leave this case to the general search.
When the initial test fails and every equation has fixed symbols
at both roots, the shortener builds a directed graph. Each root
links to every symbol on the opposite side, including nested symbols.
A rewrite can introduce only those symbols and symbols from its
matched input, unless it introduces a fresh variable. If such a
direction is reachable, all equations remain eligible. Otherwise
the shortener retries the exact test with rules whose roots are
reachable from the goal symbols. It keeps all original premises
in the certificate.
For up to 16 overlapping argument paths the shortener also checks
whether their relevant graph is a tree. Each path is then unique.
The search splits paths wherever the set of arguments using an edge
changes. It derives each shared segment once, even when some paths
traverse it backwards. A segment occurring k times costs k - 1 extra
inferences beyond its distinct edges. Connecting n overlapping paths
requires at least n - 1 such reuses. The search certifies the result
only when the segment costs attain that bound. This includes paths
that share different stretches with different neighbors.
When the split is insufficient, a checked derivation found by the
general miner can still attain the forest bound described above.
If it uses only rewrites and reaches that cost, the file search skips
the second prover pass. Extra orientation rows or critical pairs
leave room to improve the secondary score.
For two differing arguments the graph may also contain cycles.
`GraphDistance` prices the four private tails from the endpoints.
Two auxiliary vertices attach those prices to every possible start
and end of a shared segment. `FindShortestPath` selects the segment
in both relative orientations. Its distance plus one inference for
reuse competes against two separate shortest paths.

To see why this suffices, project a proof onto each argument and
choose one simple path of cited premises for each. Disjoint paths
require at least the sum of the two individual distances. Otherwise
their union connects all four terminals, and sharing a premise
requires at least one inference beyond the number of distinct
premises. A spanning tree of the union gives either disjoint paths
or two paths with one common interval. The search covers both cases.

`FindShortestPath` gives the minimum inference count for those premises.
The used axioms must connect the endpoints. Connecting the disequality
and at least that many distinct axiom leaves needs at least that many
binary inferences, and one rewrite per path edge attains the bound.
Ties favor fewer added premise lines. A checked trace in this fragment
therefore needs no further native search.
Before expanding either endpoint, the shortener checks for reflexivity
and for a single axiom rewrite. It matches both sides together at each
possible position in the common context. This needs no generated terms
and works even with a one-state limit. If neither check succeeds, a
proof with two rewrites and no critical pairs already minimizes both
inference counts. The shortener drops unused rows and skips expansion.

For longer proofs it intersects one-step axiom rewrites before trying
the paclet's proof-checking unifier. Variables missing from the matched
side stay independent on the two paths until unification. Remaining
free variables take a goal constant. The state and term limits bound
the edits per endpoint. Multiple axioms producing the same term
occupy one state since their dependency costs agree. After exact
matches, the search groups edits
by outer symbol and arity, allowing a variable root to match any group.
If there are more than 1024 pairs, check each group separately.
When every possible partner repeats a variable at the same two
positions, require the corresponding subterms to agree. A variable
root on the opposite side disables this filter. An edit with
distinct ground subterms there cannot unify. Skip a comparison hidden
below a variable. For partially instantiated subterms, check all
mandatory equalities together with one substitution per edit. This
rejects nested head conflicts, cycles and inconsistent bindings before
spending any of the pair budget. If the group exceeds 1024 pairs,
compare up to eight distinct sets of repeated positions among at
most 128 partners, including equalities beyond the shared ones.
Fall back to common equalities above 4096 edit and pattern pairs.
Keep an edit if any set is consistent. A partner without repeated
variables disables this extra filter. Apply this filter in both directions.
If the remaining pairs still exceed
the budget, try the edits with the fewest potential partners first.
Count only symbolic partners for a ground
edit since exact matches were already checked. When a group could
exhaust the 1024 attempts, the search indexes fixed heads
at up to 64 positions. It reserves slots for the first six levels,
then fills unused slots from levels seven through twelve. Repeated
variables use the same sampling scheme in a separate set of 64
positions so that deep equalities can reject inconsistent bindings.
It tests shallower
positions first and stops adding filters once the remaining pairs fit
the budget. If the bucket still exceeds its share, repeat the
equality check in both directions inside it, inspecting at most
4096 candidate pairs across buckets. A fixed symbol can rule out
the one partner that did not impose a repeated variable. A variable
at or above the tested position matches every
head. The unifier still checks every surviving pair it tries. A
successful join can introduce a term absent from the source proof.
If the join fails at depth two or greater, check whether one
axiom connects concrete terms already
present on opposite sides. No additional state is needed. A single
rewrite on concrete terms can only occur at the root or along the
unique branch that differs. Follow that branch as in the direct
axiom matcher, including positions below the indexed levels.
When at least one edit contains fresh variables,
try a middle axiom in both directions. Prefer symbolic edits on each
side. If those fail, try existing concrete edits on one side against
symbolic edits on the other, in both orders, even when no state
remains for another expansion. In that case the middle
axioms must preserve the set of variables. Introducing fresh variables
from a concrete term still requires an expansion. The proof checker unifies
both sides in one call so a binding on the left also constrains
the right. The three variable sets are independent. Try the root and
the same sampled positions used for indexing the left edit. Also
try each occurrence of a repeated fresh variable. A rewrite can
change one copy while another fixes its original value. Unify the
subterm with the pattern and the entire replaced term with the right
edit together. This can bind variables outside the rewrite while
requiring every surrounding argument to agree after substitution.
Each pairing takes up to 16 edits per side. Before cutting a
longer list, start with the opposite edits' outer symbols and arities.
Add the heads reachable through one or two root rewrites, depending
on the number of middle axioms. Retain the original heads for nested
rewrites and let variable heads match anything. Skip edits outside
that set. For one middle step on concrete terms, look through up to
six common outer functions if just one argument varies and no rule
can preserve the current outer symbol and arity at the root. Apply
the same filter at the resulting position before keeping 16 edits.
The pass tries at most 1024 unifications.
Both intermediate terms must fit the term limit
after substitution.

The other three-step search adds a concrete rewrite before the join. It alternates
between endpoints, inspecting up to 32 concrete first steps per side
and trying up to eight with nonempty continuations. Each endpoint
keeps its own set of visited terms. Returning to the starting term
or reaching the same intermediate through another first step consumes
no additional state.
If four steps could still improve the proof, it keeps all eight
neighborhoods per side. The same outer-symbol and arity check used for
interior shortcuts rejects incompatible pairs before unification.
These joins generate no further endpoint edits. The middle-axiom
search reuses both symbolic and concrete neighborhoods after one
concrete step on either side or both sides. Regardless of unused
state slots, one middle axiom can connect concrete terms in these
neighborhoods as well. This gives a five-step path with just two
generated terms per side. Two middle axioms still require at least
one symbolic edit. Another
four-step join uses two consecutive rewrites at the same position
between the original symbolic edits. If the outer symbols disagree,
try two root rewrites or one root rewrite paired with a nested edit
from the opposite side. Try both orders, including at a single
conflicting subterm under a shared context. Give the second axiom fresh variables and
unify the first input, shared subterm and full result in one call.
When exactly two separate branches have conflicting fixed heads,
also try one rewrite from each side. Stop at the first mismatch
on each branch. Unify both input patterns and the two complete
replacement terms together, including repeated variables in the
unchanged context. Check the size of all three instantiated terms.
Reuse the same
concrete first steps on either or both sides for five- and six-step
joins. Try shorter joins first. All variants share
one budget of 1024 middle-axiom unifications per window. These
candidates compete with the graph search.
At depth two or higher the interior scan also tries these joins
on up to eight segments with edits at both ends. Reuse the endpoint
edits from the two-step scan. Prepare middle axioms once on demand
and reuse them across all selected windows. Give priority to
two symbolic edits or a concrete edit outside the current path
facing a symbolic edit, followed by two concrete
branches outside the path. Only try bridges shorter than the segment.
The same edge reader used for input derivations adds their signed
rewrites to the path search. The final TSTP derivation must replay.

The search keeps alternate derivations from the traces and tries
one-step rewrites using earlier parents. It uses the same repeated
term search as the object form to derive shared ground equations.
For equations used repeatedly inside larger terms, the pair matcher
extracts the two subterms at the rewrite position. The search counts
these alongside the goal terms so it can discover repeated work hidden
inside a trace without counting unchanged surrounding arguments.
It also counts matches of quantified patterns across different
arguments. When both sides mention the same variables in the same
first-occurrence order, renaming them consistently lets the path
search join equations written with different variable names.
For equations that permute up to three variables, the search uses
`Permutations` to enumerate consistent variable names on both sides
of each equation with that many variables. For larger variable sets
it uses the identity and up to five frequent permutations observed
in the equations and their reversals. The derived row still
cites the original equations.
For repeated ground subterms, the same interior rewrite matcher
also connects goal subterms to sides of known ground equations. The
object and file searches both extend paths from a proved equation
in either direction.
When a file trace cites a derived lemma repeatedly, the search also
tries the same paths using only original premises. This can expose a
cheaper derivation hidden by the direct edge for the lemma.
Each new equation cites its two earlier parents in a rewrite row.
Pooling checked traces can introduce an alternative whose parent
appears later in the pool. The shortener uses strongly connected
components to identify new dependencies that could close cycles.
For up to 64 affected rows it uses `VertexOutComponent` to admit
alternatives whose parents are still outside the row's descendants.
Two mutually conflicting choices can thus contribute one safe route.
`TopologicalSort` orders the surviving derivations so that every
citation precedes its use, even when its label has a larger number.
The search groups the rows by increasing depth across all accepted
derivations, then adds generated rewrites consistent with this order.
This lets a shallow unused row support an earlier, deeper lemma.
This keeps a generated reverse rewrite from blocking a checked alternative.
Rows with identical choices of inference kind and optional derived parents
can choose together. Each keeps its own references to axioms and required
rows, and preserves parent order. Choosing the least costly kind used
by any live member of the group adds no new parent to the proof.
For up to 256 assignments across groups of reachable derivations,
the search compares all combinations by the cost
of their distinct live ancestors. In parent order, the search unions the required ancestors of
each derivation's parents and intersects the results across alternative
derivations. This finds shared ancestors even when the immediate parents
differ. One bit per row records membership.

Above 256 assignments, if every row with alternatives is required,
each alternative has a fixed set of optional ancestors. The search
reads these sets from the same bit masks and applies the weighted
minimum cut used for path citations below. An extra marker for each
critical pair choice charges its fractional penalty even though the
row itself is mandatory. A complete cut can coordinate changes across
more than 24 optional parents.

Otherwise, or if the cut fails, `ConnectedComponents` splits the graph
of possible dependencies at free axioms and required rows. Each component
still includes these rows in its cost so their reuse is free. Independent
components get the same 256-assignment budget each. Components still
above the limit use greedy replacement, changing equivalent rows
together so the last users of a shared dependency can drop it in one move.
When no single group improves the proof, the search tries up to 256
joint replacements that remove a common parent from different groups
or let them share a previously unused parent.
It scores the resulting live proof including any new dependencies.
For up to 24 optional rows, the shortener then uses
`SatisfiabilityInstances` to try up to 64 dependency sets. Each enabled
row needs at least one derivation with all its parents available.
Reconstruction favors rewrites over critical pairs, then drops unused
rows. When the expansion has at most 256 terms, `BooleanCountingFunction`
limits optional rows to those that can beat the current score. Ties
in row count can still improve the critical pair count.
Blocking the surviving set and its supersets skips only proofs
that cannot improve on that set. Reaching the model limit can still
leave incomparable sets unexplored.
Before looking for a new path, the search also checks alternatives
for unused lemmas in parent order. It selects the cheapest derivation
given the choices already made for its parents, leaving all citations
in the current proof intact.
If the goal path changes its citations, it repeats dependency selection.

It also collects single-side rewrites from
checked goal traces and uses `FindShortestPath` to connect known terms.
These existing steps can span more than the expansion depth. New paths
from either endpoint can enter this graph at any term in a checked trace.
For chains longer than two rewrites, the same matcher checks for
single-step shortcuts between internal vertices. An interior rewrite
can also reach a term discovered by either endpoint search. The graph
then includes the path to that term without another round of expansion.
As in the object search, two distinct vertices may also reach the
same new term. The file search tracks up to `StateLimit - 1` such
candidates during the interior scan and keeps every citation of a
shared term. This can shorten a segment outside the symbolic join budget.
When the table fills, use `Hash` to remember the first source for
up to 512 distinct fingerprints among 4096 skipped edits. If two
different sources produce the same fingerprint, revisit up to 64
such sources. Keep confirmed meetings and reuse only unmatched slots.
The second scan groups exact terms again, so a hash collision cannot
create a proof edge. A one-state search skips both scans for new terms.
The final path graph also includes ground equations from the problem
and proof directly. These edges need no term generation, so even a
one-state search can use a whole chain of known ground equalities.
The interior matcher also connects these known endpoints by
quantified rewrites without introducing any further vertices.
For equations with one side containing all variables, the search also
matches normalized patterns against goal subterms, followed by terms
from the checked chain, the hint traces and remaining ground equations
in that order. It takes up to
four binding tuples and applies each consistently across equations
of matching variable count. When a rule erases arguments, it tries
the order on the side containing all variables as well as the order
with surviving variables first. A single tuple can expose a whole path
through unseen terms. This pass admits at most `StateLimit - 1` new
terms and checks the term limit on both sides of each instance.
When both goal sides have the same outer symbol, the object path
builder can also lift known edges into matching arguments. The same
graph serves up to 16 proper segments of the checked chain whose
endpoints have a common outer symbol and arity. On each side it
considers up to 256 compound terms already reached and up to 256
nearby compound terms from the ground graph using `GraphDistance`.
It discards terms without a distinct partner of the same symbol and
arity on the opposite side. A constant argument in a component
containing only constants needs a partner from that component.
The search keeps 16 terms per side and tries up to 16 matching
pairs. If slots remain, it checks up to 256 other compatible graph
vertices for partners of the reached terms. Two lifted paths can
then meet at an equation unreachable from either side on its own.
When the new partners lie in separate components, up to 256
compound terms in those components can fill the remaining pair
slots with a middle segment.
These terms need not occur in the checked chain or be within the
expansion depth.
The shortener checks
the resulting terms against the size limit and allows a total of
at most `StateLimit - 1` intermediate terms. It keeps all
matching citations at each step for dependency selection.
Derived equations still pay their full dependency cost.
If each side of an axiom has a variable missing from the other side,
the direct matcher checks up to 256 proper segments of two or more
steps. Matching both endpoints together avoids the
four-binding limit on generated rewrites. When the path already
contains a term above the generation limit, the direct scan includes
all axioms. It can connect known endpoints without generating a new term.
For paths of four or more steps it also reuses the two-step
join on up to 16 proper segments of at least three rewrites. It scans
up to 256 segments, skipping pairs with no compatible
outer symbol and arity. When neither side contains variables, the
resulting term sets must intersect even if all heads agree. Otherwise
the same compatibility test applies to fixed positions sampled from
the first edit at each endpoint, using the same 64 positions. The filter
compares the heads of all edits at each sampled position. Missing
and variable arguments are wildcards. The search caches rewrites,
positions and heads at each endpoint. At depth two, if no rule
introduces a fresh variable, the longer scan considers segments
where both endpoints can leave the path. Two concrete rewrites
on each side can meet through a nested substitution. When both
state tables are full, the middle matcher can still connect two
known concrete edits with one axiom. Check those pairs even if
other entries contain fresh variables. All matches share the same
unification budget.
When more than 256 segments are eligible, reserve 128 slots for
short segments and 128 for long ones. If only some starts of a given
length fit, `Subdivide` spreads them across the proof. Both direct
matches and joins use up to 32 of the long slots for otherwise unsampled pairs where
both endpoints match rules introducing fresh variables. Sample up
to 16 distinct term positions among the first 128 matches of at
most 64 such patterns. If fewer than two sites match, spend unused
pattern and hit slots on quantified rules with a fixed input head
that require no fresh variables. Check those pairs first. The direct scan can
match known terms even when the state limit precludes generating
intermediate terms.
Both edges through each new meeting term enter the graph for
another shortest path comparison.
If several lemmas label the same edge, it favors the one with fewer
ancestors. It compares an unweighted shortest path with a path weighted
by dependency count, charging shared dependencies once when scoring
the results. It builds distinct unions of dependencies, including
those of parallel rewrites that can reuse a more expensive lemma.
The unrestricted shortest distance plus the cost of a union bounds
the cost of any route using all those dependencies. Unions that
cannot improve the proof are discarded before adding another label.
When more than six optional labels remain, two calls to `GraphDistance`
give a stronger bound for each edge. Even the cheaper direction must
pay for reaching one end, crossing the edge, reaching the goal from
the other end and proving the cited lemma.
The same block decomposition used for object proofs removes branches
outside any simple route before counting how often each row is used.
Removing the endpoints also separates mutually exclusive branches.
The search counts a row at most once per edge and uses the maximum
count across branches. A simple path cannot visit a second branch
without revisiting an endpoint. Within each branch, the path can
take only one departure edge and one arrival edge.
At each interior vertex at most two internal edges can survive.
For each dependency, the largest degree excess above two and half
the sum of all excesses rounded up both bound how many edges must
be dropped. An omitted edge can cover excess at its two ends.
In a cyclic branch, the internal edges using a row must also form a
forest along any simple route. Their count cannot exceed the number
of incident vertices minus the number of connected components.
Rows used on identical edge sets share this calculation. The search
checks up to 64 of the largest such groups per cyclic branch.
Among parallel citations, the search keeps the cheapest and any
whose proof shares a derived row with another edge. A citation with
only private dependencies would pay its full cost on every simple path.
In this larger search, a derived row used by only one edge contributes
directly to that edge's weight. Only shared dependencies need a place
in the union search. For each allowed union, `FindShortestPath` minimizes
rewrites plus private costs. Parallel citations use the lowest private
cost available for that union. The final score counts all ancestors.
Before enumerating unions, the search also tries the cheapest path
with all shared rows available. Its rewrite and private costs give
a lower bound for every restricted path.
When more than six shared labels remain and some private costs are
nonzero, weighted distances from both endpoints bound each citation
again. The search removes crossings that cannot improve the proof
even if every other shared dependency were free.
Any route crosses each distance layer separating the endpoints.
The search intersects the shared dependencies of all citations crossing
each layer, using the existing distances from both ends. Rows required
at any of these crossings go into every union.
The search considers each citation's shared rows before combining
them. If more than 64 unions survive, expansion stops. On a graph with
at most 256 edges and cycle space dimension at most six, `FindPath`
can enumerate all simple routes. Two paths with the same endpoints
differ by an element of that space, giving at most 64 routes.
If the whole graph exceeds this bound, the search adds the bounds
for mutually exclusive branches, dropping branches that cannot
reach both ends. Enumeration still requires a total of at most 64.
If that bound fails, a shortest path identifies the sequence of
biconnected components between the endpoints. Every simple route
must traverse those same components via the same articulation
vertices. Use `KVertexConnectedComponents` and `FindPath` to enumerate
local paths, budgeting 64 paths and 256 citation assignments in
total across components. When a local cycle bound exceeds two,
apply the same exclusive branch bound before debiting the budget.
Each bridge on the route is mandatory. Pass its citation choices
directly to the optimizer without multiplying them across consecutive
bridges or spending a path enumeration slot.
Intersect the dependency sets of all citations for each bridge.
Every route pays for the union of these intersections and the
dependencies forced by distance layers in the enclosing search.
Subtract those rows from every citation before grouping local
choices. This can eliminate alternatives even on paths that still
need some additional dependencies. Within each
block, run `FindShortestPath` using only citations covered by that
union. If it matches the unrestricted distance, keep that path and
its actual citations without enumerating alternatives. No route
can use fewer local steps or add fewer dependencies.
Before charging a local path against the assignment budget, group
steps with identical dependency choices as described below. Each
step retains its own citation when the assignment is expanded.
Each local assignment acts as one citation
with the union of its dependencies. Every rewrite beyond the local
shortest distance costs one additional unit unique to that block.
Only one alternative is selected per block. The existing citation optimizer then
charges a shared lemma once across the whole route. Reassemble
the selected paths in traversal order. Also try this decomposition
when at most 64 paths exist but parallel citations exhaust the
per-path assignment budget. A bridge common to 64 paths then needs
only one selection. If any component exceeds
the budget, keep the bounded search below.
If parallel citation choices expand this list to at most 256 proofs,
the search compares all of them at full dependency cost.
Above that limit each route discounts dependencies present in every
choice for at least one of its steps. It collapses equal remaining
sets and, for steps with at most 64 distinct sets, removes strict
supersets. If this brings the total within budget, the remaining
assignments suffice for an exact comparison on the graph.
The same grouping used for lemma derivations also applies to steps
with identical remaining dependency choices. Such steps can agree
on one option without adding a dependency. Each step retains its own
citation for that option. The search counts grouped assignments
before constructing the tuples.
If the product still exceeds 256, `ConnectedComponents` links choices
that can pay for a common optional row. Different components have
disjoint optional costs, so the search minimizes them separately if
their assignment counts sum to at most 256. The comparison retains
the critical pair penalty. For larger assignment counts with up to
24 optional rows per route, the existing satisfiability method checks
which row sets permit a citation at every step. The routes split a
budget of 64 solver calls. An exact result requires every route to
exhaust all potentially cheaper sets or admit an exact cut.

When the model search is too large or unfinished, the existing goal
cut can handle binary choices between sets of optional rows. Each
choice links the first row of either set to every row of the other.
This forces each set onto one side of a bipartite graph with the
other set opposite it, using only linear space per choice. A temporary
root links one vertex per component so distance parity orients all
choices consistently. Each row pays its cost once across all uses.
Integer capacities preserve the rational critical pair penalty.
For a single connected component, a link between rows of equal
distance parity identifies a choice on an odd cycle. The solver
tries each alternative of that choice separately, marks the new
mandatory rows and retries the cut. It handles a choice with more
than two alternatives the same way. The retry splits at most eight
leaves of the route's assignment budget across alternatives. It
selects the cheapest union only when every branch finishes.
The same cut can reduce ground proof citations after the assignment
budget runs out. If a cut fails, the search can still enumerate small
independent components and apply one cut to the remaining components.
If that cut fails, spend one leaf on each large component that
admits a cut without branching. Divide the remaining budget among
the unresolved components, allowing up to eight leaves each. Remove globally
mandatory costs before branching locally. Accept the combined
assignment only if all components finish.
This handles a small odd cycle or a three-way choice alongside a large
bipartite component. The routes share a budget of 256 assignments for
this retry. The combined answer requires both solvers to finish.

Otherwise one additional weighted shortest path divides each
optional shared row's cost by
its use count bound within the current branch. Removing the two
endpoints separates the branches, so a simple path cannot collect
a discount for reuse in a different branch. This can uncover
routes that reuse many different lemmas. Parallel citations compete
at the resulting prices. The full dependency union determines whether
the route improves the proof. Each retained
union must permit at least one citation across every distance layer.
The filter checks up to 1024 unions together, using one bit per union
and intersecting the masks of all required parents of a citation.
If fewer than 64 remain, the search also pairs dependency sets that
meet at an internal vertex with at most eight distinct sets.
`ConnectedComponents` also finds pairs separated by rewrites needing
no additional shared rows. When these pairs connect a group of three
to eight dependency sets, the search also considers their full union.
All candidates must pass the same cost and layer tests, and the
final path pays for all intervening rewrites.
The search tries up to 64 of the cheapest such unions, breaking ties
in favor of rows that occur on more distinct edges.
Otherwise the search minimizes cost across the known
graph for fixed dependencies. Strict replay checks the selected
directions.

Bidirectional breadth-first search keeps up to
two routes per term. A route is discarded if a route of equal or
smaller depth needs a subset of its ancestors. When more than two
remain, it keeps a shortest route and ranks the others by combined
rewrite and dependency cost. The search saves up to 512 edges from
routes displaced by that limit for the weighted path graph. It
connects them to retained paths from either side. It also checks
up to 64 meeting terms reached through a displaced prefix, so the
other endpoint need not reach the prefix itself. An expensive
citation can become the cheapest choice when the other side already
uses its dependencies. A later arrival can propagate to the
next depth without expanding the earlier route again. At the state
limit the search stops adding terms but can still improve citations
among known terms within the depth limit. The search keeps up to
256 additional rewrites between the two sets of reached terms.
With only premise rules, the second search checks at most 256 terms
from its final frontier for these crossings. A full first search also
rechecks up to 256 terms with depth remaining, since a rule erasing
an argument may only match from that side. When both searches fill,
the second indexes up to 128 edits to omitted terms, keeping up to
two per term so a second citation can share dependencies with the
opposite path. Even when all slots are full, a later citation
can replace those on the same edge that need a superset of its
dependencies. After the table fills, scan up to 4096 more edits
and retain up to 512 fingerprints with two sources each.
A hit from the other side can
trigger up to 32 source replays in total. Only an exact match
can contribute an edge, with the same two-citation selection.
If the first search reaches one of those terms too,
the two edges can use
remaining slots in the 256-edge budget after direct crossings. Neither
search expands the omitted term. At a join, shared ancestors
count once across both paths. Rules with more than twelve applications
on either side are skipped. When a reverse rewrite needs variables that
the forward rule erased, the goal search matches the replacement pattern
against subterms of the current goal and its proof. It tries up to four
of the smallest observed binding tuples per direction, keeping arguments
from each match together. Ranking counts every occurrence of an erased
variable in the replacement and excludes expansions that already
exceed the term limit. Ground tuples from checked hints can fill
unused slots without displacing any from the current proof. Later
passes use only the accepted proof.
Strict Wolfram Language replay checks sources, hints and improvements
without calling a prover. Candidate certificates stay in memory.
The shortener writes only the final candidate to a temporary file
and replays that file before renaming it to the destination. A failed
write aborts publication. Search is bounded and
does not guarantee minimality. See `wl/THVMLink/Tests/atp_shorten.wlt`.

## Joint Sheffer search

The separate C experiment in `tools/atp_shorten.c` works on explicit
single-position rewrites of NAND terms. It writes `(xy)` for `x NAND y`
and knows two single axioms, called the alternate and the original axiom
below.

| `--problem` | Axiom A |
| --- | --- |
| `alternate` (default) | `((a((ba)a))(b(ca))) = b` |
| `wolfram` | `(((ab)c)(a((ac)a))) = c` |

A joint proof derives the three Sheffer identities from one of them.

| Target | Equation |
| --- | --- |
| T1 | `((aa)(aa)) = a` |
| T2 | `(a(b(bb))) = (aa)` |
| T3 | `(((aa)b)((cc)b)) = ((b(ac))(b(ac)))` |

With `--problem=alternate-commutativity` or `--problem=wolfram-commutativity`
the only target is TC, `(ab) = (ba)`. The option comes before all others.

The objective counts each rewrite of every row once, so a lemma costs its
derivation once and one rewrite per use. Ties go to the smaller total
number of prefix symbols, counting each variable and NAND once per
occurrence in all terms except the last of each row. The peak is the
number of NANDs in the largest term.

### Input and build

The program reads a proof from standard input and writes the result to
standard output in the same format. The axiom comes first. Every other
row has a heading with its label and equation, then a block with the left
side and one line per rewrite. This is how a proof starts.

~~~text
A  ((a((ba)a))(b(ca))) = b

## L2  `(a((ba)a)) = (((ca)(((a((ba)a))(ca))(ca)))b)`

```text
      (a((ba)a))
-A    (((ca)(((a((ba)a))(ca))(ca)))((a((ba)a))(b(ca))))
+A    (((ca)(((a((ba)a))(ca))(ca)))b)
```
~~~

A signed label names the equation used, `+` from left to right and `-`
from right to left. It can cite the axiom or an earlier row. A space
always separates the label from the term. The rows T1, T2 and T3 have to
be present. Replay checks the axiom, the target equations and each
replacement by matching both sides with one simultaneous substitution.
It stops with an error if anything fails.

Build with a C11 compiler. The discovery build adds the passes that use
the clause solver and larger tables.

~~~sh
cc -std=c11 -O3 tools/atp_shorten.c -o search
cc -std=c11 -O3 -DATP_SHORTEN_DISCOVER tools/atp_shorten.c -o discover -lm
./search 0 1 < proof.md > checked.md
~~~

The last line replays a proof, prints it and reports its rewrites,
prefix symbols (`area`), peak and number of lemmas on standard error.
Check the result of any other pass this way, using a build whose bounds
admit it. The tests in `tests/atp/test_atp_shorten_*.c` cover the parts of
the program on small examples. Build and run one with
`make bin/test_atp_shorten_lift && bin/test_atp_shorten_lift`.

| Compile-time setting | Effect |
| --- | --- |
| none | 127 prefix symbols per term, 63 rewrites per row, 62 input equations including the axiom |
| `ATP_SHORTEN_WIDE` | 191 prefix symbols per term |
| `ATP_SHORTEN_PEAK=N` | at most N NANDs in any term, temporary ones included, from 1 to 255. It takes precedence over the wide setting |
| `ATP_SHORTEN_LONG` | 95 rewrites per row |
| `ATP_SHORTEN_TERMS=N` | N - 1 rewrites per row, with N from 64 to 256 |
| `ATP_SHORTEN_DISCOVER` | the discovery build |

These bounds change which temporary moves fit, so they can change the
result even for small inputs. Builds with more than 63 rewrites per row
reroute only segments of at most 12 steps in longer rows.

| Arguments | Pass |
| --- | --- |
| `0 1` | check and print the input |
| `MOVES SEED [CEILING]` | [random walk](#random-walk) |
| `MOVES SEED --compact [PASSES [CEILING]]` | [ties with smaller terms](#compaction-and-lemma-count) |
| `MOVES SEED --lemmas REWRITES [CEILING]` | [fewest lemmas](#compaction-and-lemma-count) within a number of rewrites |
| `--inline REWRITES` | remove one lemma within a number of rewrites |
| `--auto`, `--auto-peak` | [automatic shortening](#automatic-shortening), fewest rewrites or smallest peak first |
| `--refine`, `--refine-peak`, `--exchange [--bounded]` | [exchange equal-length paths](#exchanging-equal-length-paths) |
| `--escape [--bounded]` | [trade rewrites for lemmas](#escaping-a-plateau) for a while |
| `--extract PASSES` | [share repeated paths](#extracting-reusable-paths) |
| `--peak PASSES [REWRITES]` | [smallest peak](#lowering-the-peak) within a number of rewrites |
| `--joint PEAK` | [choose routes across rows](#choosing-routes-across-rows) within a peak |
| `--combine FILE [--targets]` | [combine two proofs](#combining-automatic-proofs) |
| `--reprove BINARY [WIDTH]`, `--schedule BINARY [WIDTH]` | [reprove segments with FindProof](#reproving-segments-with-findproof) |

A walk of at least one move, alone or with `--compact`, accepts
`--reroute` as its last argument. The discovery build has these passes
in addition.

| Arguments | Pass |
| --- | --- |
| `--discover [--escape]`, `--discover-seed` | [find a different proof](#discovering-a-different-proof) |
| `--sheffer [--bounded]` | derive T1, T2 and T3 from the rows of a commutativity proof. It needs one of the two commutativity problems. The bounded form is faster and can fail to find T3 |
| `--swaps [--windows]` | [move commutativity between rows](#moving-commutativity-between-rows) |
| `--swaps --joint` | [choose citations and argument orders together](#choosing-citations-and-argument-orders-together) |
| `--swaps --paths`, `--escape --paths` | [select paths and argument orders together](#selecting-paths-and-argument-orders-together) |
| `--swaps --pivot` | [prove commutativity through a shared law](#proving-commutativity-through-a-shared-law) |
| `--windows` | [search inside rows](#searching-inside-rows-with-the-discovery-engine) |
| `--lift [--joint]` | [recompute substitutions](#recomputing-substitutions-along-a-chain) |
| `--choose [FILE]` | [choose lemmas and paths together](#choosing-lemmas-and-paths-together), also from two proofs |
| `--passes ROUNDS [JOBS [WIDTH [LIMIT]]]` | [search over the order of the passes](#searching-over-the-order-of-the-passes) |
| `--part=CUT,BEHIND,SEED` in front of a pass | [work on one part of the proof](#searching-one-part-of-a-proof) |
| `--vary` | [look for other laws](#searching-one-part-of-a-proof) at up to two more rewrites |
| `--explore SECONDS [JOBS [LIMIT]]` | [random passes on random parts](#growing-a-set-of-proofs) of a growing set of proofs |
| `--boolean [PEAK]` | [smallest Boolean peak](#lowering-the-boolean-peak) |

### Results

The counts below come from this program and from FindProof, without a
published proof or a manually chosen intermediate equation as input. The
proofs are not part of the repository, so these runs cannot be repeated
from it alone.
All counts are upper bounds. Only the smallest NAND peak for the alternate
axiom has a [proof of optimality](#optimal-nand-peak).

| Rewrites from one axiom | `wolfram` | `alternate` |
| --- | ---: | ---: |
| Commutativity | 50 | 23 |
| T1, T2 and T3, complete run within 15 seconds on one core | 86 | 57 |
| T1, T2 and T3, longer search | 85 | 57 |

A complete run for the three targets calls FindProof twice. The first
call proves commutativity. The second one suggests lemmas for T2. A
separate converter, also outside the repository, derives every lemma
again as signed rewrites. Then `--sheffer` proves the targets and the
other passes shorten the joint proof.

For the alternate axiom, different passes favor different measures.

| Joint proof from the alternate axiom | Rewrites | Lemmas | Peak NANDs | Prefix symbols |
| --- | ---: | ---: | ---: | ---: |
| Fewest rewrites, longer search | 57 | 16 | 45 | 1,085 |
| Fewest rewrites within 15 seconds | 57 | 14 | 45 | 1,141 |
| Peak 26 | 58 | 17 | 26 | 990 |
| Peak 24 | 59 | 18 | 24 | 975 |
| Lowest NAND peak | 65 | 20 | 16 | 983 |
| Lowest Boolean peak, 25 | 67 | 20 | 18 | 1,037 |
| Eight lemmas | 109 | 8 | 49 | |
| Seven lemmas | 126 | 7 | 66 | |
| Six lemmas | 133 | 6 | 93 | |
| Five lemmas | 184 | 5 | 93 | |
| Four lemmas | 395 | 4 | 172 | |

Lemma counts describe sharing. Expanding every citation reduces the
lemma count to zero at the cost of repeating its proof at every use.

### Automatic shortening

Use `--auto` to shorten a checked chain without supplying a random
seed, a pass count or a peak.

~~~sh
./search --auto < proof.md > result.md
~~~

The first pass tries the joint dependency search up to the build's
term capacity. It can trade a larger peak for strictly fewer rewrites.
The next pass tries to lower the peak within the new rewrite count.
The resulting peak bounds the terms in subsequent
passes. Each pass extracts reusable paths, falls back to overlaps,
reroutes citations and shrinks intermediate terms. When a pass improves
neither rewrite count nor total prefix size, a fixed-seed walk gets
256 moves per remaining rewrite. Equal-length moves can grow the total
prefix size by up to one twelfth of its starting value. The walk must
save a rewrite to replace the deterministic result.
This gives no global lower bound on rewrite count.

On an 89-step proof from completion the deterministic phase reaches 85
rewrites and the walk saves one more. From another 89-step proof with
peak 16 the joint pass reaches 84 at peak 29 and the peak pass reduces
it to 25.

Use `--auto-peak` to minimize the peak first and recover rewrites
afterwards, or `--joint PEAK` for a hard ceiling on the route search.
Each pass of `--auto-peak` allows two extra rewrites to pay for a new
overlap and requires a smaller peak or fewer occurrences of that peak.
The next pass bounds intermediate terms by the current peak. When the
search stalls, the same extraction and walk as `--auto` run within that
bound. The shortest proof seen at the lowest peak remains available if
later passes spend more rewrites.

### Lowering the peak

The separate `--peak PASSES [REWRITES]` objective minimizes the largest term,
then the number of terms tied for largest. It uses the existing
overlap miner and allows two-step bridges of equal length when
their intermediate term is smaller. It can retain a lemma cited
only once to avoid expanding large expressions. Rerouting can
recover steps if the peak score does not increase.

The limit on rewrites must accommodate the input. The miner checks it
after rerouting each improvement, so a temporary two-step lemma can pay
for itself. If a candidate still exceeds the limit, the miner continues
with the next overlap. For example, one pass lowers the peak of an
86-step proof from 29 to 25 NANDs. An intermediate proof takes 88 steps
and rerouting brings it back to 86.

A build with `ATP_SHORTEN_PEAK` set to the peak reached can then reduce
the rewrite count without raising the peak again.

### Lowering the Boolean peak

The discovery build also supports `--boolean`. Its peak score measures
terms in Boolean notation. Boolean notation is reversible. Each operator
has one ordered NAND expansion. For example, `x IMPLIES y` expands
to `(x(yy))`, while `y IMPLIED BY x` expands to `((yy)x)`. Interchanging
the arguments of a commutative operator can also change the tree.

The dictionary covers all 16 binary Boolean functions. Projections
use the operand itself. Negations duplicate it. Constants use a
single encoding letter, and each binary pattern can match compound
operands. The C scorer matches the reversible templates bottom up,
counting each displayed variable, constant and operator once. The five binary templates and their
negations cover ten functions. Two projections, their negations and
the two indexed constants complete the dictionary. Scores from
unrestricted truth-table simplification are incomparable.

Search both the input proof and the result of the NAND peak search.
Compare Boolean peak first, then rewrite count, then NAND peak and
its multiplicity. Count the rewrites in the selected rows after
the comparison, excluding the axiom. On each route the pass identifies two variables
in a lemma attaining the peak, then
tries to repair its callers with ordinary two-step rewrites. If the
remaining failures lie in a single row, preserve the steps before
the first failed citation and require the repair to reach at least
the end of the last failed citation. The critical-pair miner tries
the new lemma alone in either direction, starting at the farthest
endpoint. It also tries the lemma and one old rewrite in either order to reach a later
term of that row. The second order matches the new lemma from that
later term and reverses the citation at the join.
Both orders query the existing edit index in blocks of 64. Full
unification still checks every surviving pair before scoring.
The peak over the unchanged rows stays fixed throughout the repair.
Stop trying a new lemma once the trial reaches the larger of that
peak and the lemma's own peak.
A failed last step can also be repaired by identifying variables
in a dependent lemma, provided all its uses still replay.
If both searches stall, reverse lemmas citing the peak equation at
the end only. Negate the direction of every downstream citation
of each reversed lemma. This lets the same prefix repair work at
the other end. The targets keep their original direction. On a
62-step proof the retry reduces the Boolean peak from 33 to 25, using
68 rewrites at NAND peak 18.

For a peak immediately after a forward citation of a single-use lemma,
try contracting both the lemma output and its instance by the same rule.
Append the contraction to the lemma. Use a two-step join to bypass the
old peak in the caller. If the other passes stall, try the same
operation for a backward citation by reversing the single-use lemma
and its citation. Restore both after each trial and retain only a
strict improvement. For a peak just before a citation, read the
paths backwards and repeat both trials. Restore the original
direction of every target before comparing results.
Alternate the searches while the overall
score strictly decreases, then inline single-use lemmas within the bound.
Before inlining, a 67-step proof grows to 71 rewrites at NAND peak 16
while its Boolean peak falls from 33 to 25. After inlining it uses 70 at
NAND peak 23. Run joint search with the
same Boolean bound on the intermediate term of each two-step join.
Both path selection and reconstruction use this check. This removes
one more rewrite, reaching 69 at the same two peaks.
If neither route beats the starting Boolean peak of the low-NAND
proof, retry that proof with the larger endpoint of every lemma
first. Reversing a lemma reverses its steps and flips every use.
Keep the axiom and all targets in their original directions.
Retain the previous winner on a tie or if the retry exceeds the
NAND bound.

The optional NAND cap of `--boolean PEAK` must admit the input. Check
the cap after specialization, then enforce it on every inlining and
join. A route that exceeds the cap cannot displace the input. On a
66-step proof at NAND peak 16, `--boolean` gives 68 rewrites at NAND peak
18 and `--boolean 16` gives 69 at NAND peak 16. Both reach Boolean peak 25.

### Discovering a different proof

The optional discovery build reserves extra space for derived equations
and for two symbolic edits per side. It reads one proof from standard
input and uses no other proof.

~~~sh
./discover --discover < proof.md > result.md
./discover --discover --escape < proof.md > shorter.md
~~~

The second command continues directly from the selected proof through
the [two lemma walks](#escaping-a-plateau). Use `--discover-seed` to stop
after joint selection. Both discovery modes first run
the deterministic part of `--auto` through the extraction plateau.

1. Retain the three smallest new proper subterm paths and three small
   critical pairs. Try another overlap between edits from opposite ends
   of each row with at least three rewrites. Allow both parents of
   the overlap to come from the input.
   Skip rows wider than the best equation seen so far. If commutativity
   already takes three steps, an equal-length replacement can still
   expose a reusable equation.
2. Prefer short equations, then low total ancestor cost. Break ties by
   the number of distinct variables in the new middle equation, preferring
   more. This heuristic was chosen after inspecting the ties. Its usefulness on other problems is untested.
3. Extend derived equations by one ancestor at a time up to four
   rewrites, then overlap pairs of derived equations. Simplify the larger
   overlaps and replay each step.
4. Repeat with T2 and its ancestors. Retain size-preserving variants of
   small laws with their explicit rewrite costs. When two paths reach
   the same term, count an existing citation as one step and a new law
   at its derivation cost on both paths. For T3, test six
   Boolean-compatible subgoals by narrowing from both ends.
   Insert the laws they cite, apply the subgoals that match and join
   the residual paths.
5. Continue with the usual automatic path, overlap and rerouting passes.

On an 84-step proof the first step gives 109 routes from 5,199
candidates and the third a pool of 2,059 equations. Four of the six
subgoals for T3 succeed. Joint selection gives 70 rewrites, automatic
shortening 62 and the two lemma walks 61.

Both discovery modes save the prepared proof. A new search can read
its own output. It reserves generated labels by renumbering input
lemmas from 300 upward and allows the initial term bound to grow to
the input peak. After compaction it moves T2 and T3 to the end and
renumbers citations. If either target has users or no bridge is found,
it restores the prepared proof. Compare the candidate at the requested
stopping point by rewrite count, then by peak and its frequency.
This lets a longer seed compete after automatic shortening.

This experiment targets joint proofs from the alternate axiom and needs
room for nine more rows. The search is bounded and may fail on other inputs. A proof
of global minimality would require more than exhausting these candidates.

### Moving commutativity between rows

A lemma used several times can pay for exchanging two arguments once
instead of repeating that exchange in its callers. Choosing which way
to write each lemma independently can miss the saving. The discovery
build's `--swaps` pass asks FindProof's [satisfiability solver](../../src/cdcl/solve.c)
to select the argument orders jointly.

Freeze the axiom and all rows through the first proof of
`(ab) = (ba)`. For each NAND node in each later term, introduce two
bits giving its order on arrival and departure. Keep the start and
end of each target in their original order. At a fixed rewrite site,
the surrounding context keeps its order. Each application in a rule
shares its order with the matching application in the instance.
All copies of a substituted variable share the same ordered subtree,
including copies on opposite sides of the equation. These constraints
apply in both directions of a rule.

Changing a bit between arrival and departure costs one extra use of
commutativity. At an existing commutativity step the two subtrees
already cross, so opposite bits cancel the step. A sequential counter
bounds the total cost. The solver tries successively smaller bounds
under assumptions, reusing learned clauses. The pass skips proofs
with over 64 uses or with `(symbols + uses) (uses + 1) > 262144`,
counting only rows after the frozen prefix. Each solve allows 50,000
conflicts. By default the search keeps the original rewrite sites, citations
and substitution shapes. An infeasible bound only excludes this
family of edits.

The renderer inserts explicit exchanges one at a time and drops
unchanged terms. Every step has to replay at one position by its
signed citation. If rendering fails or compaction saves no steps,
the pass returns the original proof. Use `--swaps --windows` to apply
the existing bidirectional search to the result in one invocation.

On a 59-step proof `--swaps` saves one rewrite and `--windows` another.

### Choosing citations and argument orders together

`--swaps --joint` keeps each rewrite site but can change the rule
used there. Two lemmas can prove the same equation after exchanging two
children and renaming variables. Switching citations can then avoid a
later exchange. On a 61-step proof this adds one shared step and saves
one on T2 and two on T3.

Try the original citation first, then both directions of earlier rules
except commutativity, which is already priced separately. Traverse both
sides of a candidate with one binding environment, allowing up to two
reversed application nodes across the pair. Every repeated variable
must match the same subtree before rendering. Each successful match has
a selection bit. Selecting it enforces its order constraints. At least
one match must be selected per step. If several fit, use the first
selected match in the proof.

The search caps exploration at 80,000 matching calls and 512 alternatives
per position, with 16,384 alternatives across the proof. The clause arena
allows 16,777,216 32-bit words. Ask for one fewer exchange and take the
first model. Replay its substitutions, remove loops, run the usual joint
path search and minimize intermediate sizes. Keep only a strict improvement.
The original `--swaps` and `--windows` routes remain available independently.

### Selecting paths and argument orders together

`--swaps --paths` also chooses which intermediate terms to retain.
On a 90-step proof from the original axiom it reduces the shared lemmas
from 73 to 71 steps and keeps the 17 steps on the three targets.

Use the same order bits, clause solver and signed replay as in
`--swaps`. In each row after commutativity, draw forward edges
between terms at most 16 steps apart. Each edge either makes its
endpoints identical or matches both sides of one earlier equation.
Search both orientations of the equation. Descend both contexts
together, aligning the untouched siblings and every repeated binding
under the selected child orders. These comparisons treat variables
in the proof as rigid. Only rule variables can bind subterms. An
alignment may reverse at most three pairs of children.

A target always needs a path from its first term to its last. A
lemma only needs one if some selected citation uses it. Visiting
a term requires an outgoing edge unless it is the endpoint. Choosing
an edge requires a matching alignment and visits the destination.
The strictly increasing term indices ensure that this process ends.
The renderer follows the first selected edge and matching citation
at each visited term.

A direct rewrite costs one and equality costs zero. Each change of
order inside a term still costs one explicit commutativity step.
To reduce the size of the sequential counter, first compute shortest
distances `d` from the row start ignoring order constraints. Charge
a used row its distance to the endpoint and each of its selected edges
`i -> j` the excess `d[i] + cost - d[j]`. All excesses are nonnegative.
Along a path the distance terms cancel, so the sum is exactly the
number of explicit rule applications before adding exchanges. Rows
through commutativity stay fixed during this solve.

The pass asks for a strict reduction with up to 80,000 conflicts,
512 alignments per edge, 16,384 overall, 250,000 matching visits
per edge and eight million overall. It skips a graph if the counter
needs more than 64 levels or its number of inputs times the number
of levels exceeds 524,288. Any failure to select or replay a path
keeps the previous proof. On success, drop unused rows and loops,
minimize intermediate sizes, recompute substitutions and run the
existing joint dependency search. Keep only a shorter checked proof.
The limits and the fixed prefix leave global minimality open.

In `--escape --paths`, the overlap search during
lemma exchange accepts a new critical pair only if the two sides differ
in size by at most the difference for the input axiom. For these axioms
that is twelve prefix symbols. This is a search heuristic. Extracted
subproofs, peak reduction and the walk still use the full range.
The first walk and its cleanup feed the best proof seen so far to
the same path and order solver. On a 66-step proof this
produces 57 rewrites in 14 lemmas and three target rows.

### Searching inside rows with the discovery engine

The discovery build also accepts `--windows`. It applies the final
bidirectional subgoal search to up to 48 segments of at least three
rewrites, visiting later rows first and longer segments first within
a row. For three-step segments the ordinary move search deletes
loops and checks one-step edits from either end. Longer segments
keep up to 2048 edits per side covering one or two steps.
The first edit may contain fresh variables. If a fresh variable occurs
twice, a second rewrite can act on one copy while the other still
constrains its input. After a contraction, also try expanding an
individual letter. For instance, contracting two identical copies
first can avoid having to expand the same letter in both copies.
The second step and the meeting substitution
constrain the intermediate terms before replay. Only equations
preceding the row are eligible. Before each search, move independent
later rows ahead of the current row. Keep its direct and transitive
users after it and remap signed citations in both groups. Restore
the original order if the row does not shorten. No new laws are added.
The window length gives a strict upper bound on the new path.
If the left half plus two steps cannot beat that bound or the best
join so far, scan only single edits on the right. Reuse the left
edit's rejection keys across all blocks of 64 right edits.

If four steps do not connect the endpoints and five would still
save a rewrite, try up to three concrete edits at each end, giving
priority to contractions. The edited term has no fresh variables,
so the same two-step frontiers can meet without sharing variables
with the extra step. Reverse the sign of a step taken from the right
when appending it to the path.

The pass checks the signed rewrites of each strictly shorter segment,
splices it into the original path and restarts that row. After
compacting the proof and choosing routes jointly, it tries to remove
one lemma at a time. Hide that lemma and search segments of up to
five steps around each citation, admitting replacements of up to
four steps even for a single citation. Visit callers in proof order
so later callers can use the repaired earlier rows. Check both
directions of each earlier equation for a direct step before
building the two frontiers. Roll back the
whole trial if any citation remains or the compacted proof does
not save rewrites. Allow 12 searches per trial and 64 in total.

The pass then tries exchanges
including one-step segments. Replacing a single citation saves no
local steps, but replacing all citations of a lemma can remove the
cost of its derivation. Finally orient each lemma with its smaller
endpoint first and reverse all downstream citation signs as needed.
Only the final term is excluded from prefix size, so this minimizes
that sum for the selected paths without changing the rewrite count
or either peak. The axiom and targets keep their original direction.

### Choosing routes across rows

Both automatic modes finish by optimizing dependencies across rows
within their current term bound. Use `--joint PEAK` to run this pass
alone with an explicit NAND bound at least as large as the input peak.

~~~sh
./search --joint 25 < proof.md > joint.md
~~~

When the selected proof exceeds the input peak, `--joint` retries
from the original rows with a limit one NAND below the achieved peak.
Keep tightening while the rewrite count improves or ties. Stop at
the input peak or the first increase in rewrites, keeping the best
proof. For example, on a 67-step proof at peak 16 a limit of 23 first gives 65
rewrites at peak 23. Retrying at 22 gives 65 at peak 19. A limit of
18 costs two extra rewrites, so the search returns the peak-19 proof.
The early stop makes this a heuristic. The automatic modes still
use a single bound for each joint search.

The pass applies the Wolfram shortener's dependency set comparison
to the C bidirectional search. Within a row it connects earlier to
later terms by one signed rewrite or two rewrites with a common
intermediate term. A route records the steps and the set of preceding
lemmas it needs. A route with no more steps and a subset of those
lemmas dominates it. For example, when a single citation connects
two terms, every two-step bridge starting with the same lemma loses.
If the citation uses the axiom or a required target, all two-step
bridges between those terms lose.

The pass caches left endpoint edits in the existing scratch array
for one row. If the next endpoint might exceed its remaining space,
the cache is cleared and the edits can be regenerated. The right
endpoint uses the overlap miner's 64-way fixed-symbol index.
The overlap miner prepares each left edit's list of rejection keys
once and reuses it across all right endpoints and index blocks.
The keys encode fixed tree positions and their symbols. Unknown
positions impose no restrictions. Full unification still decides
whether a surviving pair of edits can meet.
The search builds rows in proof order so each reference can include
the ancestors common to every retained route for its parent. It finds
these ancestors by intersecting the dependency sets for a completed
row. The final choice starts with the union of the goals' common
dependencies. This makes equivalent choices agree on costs earlier.

The same dependency comparison works backwards across
rows. A required lemma contributes its derivation cost once, however
many rows cite it. The axiom is free and the three goals are mandatory.

Each comparison keeps up to 512 alternatives. If the reverse pass
overflows, it retries with a stronger comparison. A cheaper route can
replace a more expensive one when its savings cover all its extra
lemmas. For each extra lemma the search requires a derivation using
only parents already in the union of the two dependency sets. Since
parents precede their users, those derivations can be added to any
completion of the more expensive route. The better result survives,
with ties going to the first pass. The search reports any remaining
truncation, including losses within individual rows.
After a strict improvement the search reconstructs paths with the
unselected lemmas hidden. It prunes and inlines even when the path
cost ties the input. Inlining moves intermediate terms into callers,
where a shortcut can cross the former lemma boundary. The joint
pass repeats while the rewrite count falls. Reconstruction
accepts intermediate terms exactly at the requested bound. The older
walk retains its strict cutoff for reproducibility.

Starting from an 89-step proof at peak 16, the following results show how
allowing larger terms can save rewrites. The row order and available
equations are fixed during this pass. These counts give upper bounds.

| NAND peak | 16 | 17 | 19 | 24 | 25 | 29 |
|---|---:|---:|---:|---:|---:|---:|
| Rewrites | 89 | 88 | 87 | 86 | 85 | 84 |

### Combining automatic proofs

`--combine FILE` checks both joint proofs against the same axiom and
three targets. It tries every prefix of each proof, then scans the other
proof in order. Each imported step must match a signed use of an earlier
equation at one position. This lets a different lemma supply the same
step and avoids relying on the two proofs' local numbering. A missing
justification drops that row. A missing target rejects the combination.

With `--combine FILE --targets`, gather lemmas from both proofs before
importing T1, T2 and T3. Try both orders of the two lemma lists and
all eight ways to choose the source of each target. Keep distinct
derivations of the same equation so the joint search can choose
different parents. Skip an identical sequence of terms in either
direction. Every imported step still needs an earlier justification.
Before each target, retry missing lemmas until neither input adds a
row. A lemma citing T1 can then help prove T2 or T3 without a cycle.
Leave room for the remaining targets and reject a combination if a
target cannot replay in this order. The two original proofs remain
eligible.

Adjacent cuts can produce exactly the same proof. The search compares
each complete merge with the previous complete merge before optimization,
including row names, term sequences and signed citations. It skips both
trials on an exact match and reports the number skipped. Even a change
of citation for the same rewrite can affect which lemmas survive.

Each distinct consecutive combination gets two trials within the larger input peak.
One removes unused rows and inlines single uses immediately. The other
runs joint path and dependency selection first, while unused equations
are still available as shortcuts. Both originals compete with both
trials on rewrite count, then NAND peak, the number of terms at that
peak and total prefix size.

For example, two 89-step proofs at peaks 29 and 16 combine to 84 steps
at peak 29. An 85-step proof and the one at peak 16 combine to 84 steps
at peak 25, in either order.

~~~sh
./search --combine other.md < proof.md > joint.md
~~~

### Extracting reusable paths

`--extract PASSES` takes consecutive rewrites from the current proof
and tries them as shared lemmas. Each subterm at a common prefix
position must replay independently with the original signed rules.
The search inserts a candidate after its last dependency. It reuses
the overlap miner's cached neighbors, shortest paths, compaction
and rerouting. If no extracted path improves the proof, the same pass
tries critical pairs with the cached neighborhoods. It charges the
whole extracted path once. A tie can
reduce total prefix size and make a shorter proof possible later.

Within one pass, the miner remembers equations that gave no shortcut
in any eligible row. A later proposal can reuse a miss if its last
dependency is at least as late, so it can only serve a subset of those
rows. The discovery index groups equations by tree shape in either
orientation. For a cached miss the two equations must also match each
other in both directions, allowing a variable renaming while ruling
out a substitution that identifies variables. Proposals that found a
shortcut are always repriced, since their proof costs can differ.
Misses are specific to the term bound, its inclusivity, peak mode,
and the exchange settings. Enabling single-step exchanges can make
a previously useless equation worth rechecking.
The cache resets whenever the miner rebuilds the neighborhoods.

On an 86-step proof at peak 25, the first pass shares a two-step fragment
of one lemma with another at no net rewrite cost. The second replaces a
lemma by its five-step suffix and saves one rewrite. On the fourth pass,
an overlap saves another step. The fifth reduces total prefix size at 84
rewrites.

### Escaping a plateau

The automatic search can trade rewrites for fewer lemmas temporarily.
With `--escape`, first minimize the NAND
peak, then allow two more NAND operations. This changes which lemmas
are available to the first random walk. Allow up to four additional
rewrites during that walk. After automatic shortening, repeat the walk
with no extra rewrites. The second walk changes the supporting lemmas
at the same cost, and shortening again can save a rewrite.

The search keeps the best proof seen, including the input. It breaks
ties by peak rank and then total prefix size. The joint bound is two
NAND operations above the current peak, up to the build limit. The
walk budgets are relative to the preceding score.

For a shorter run, `--escape --bounded` starts with the 20,000-move
lemma walk, then optimizes the resulting paths and supporting lemmas.
It omits peak refinement, subsequent walks and the final automatic
walk. This bounds the sequence of passes. The caller still sets a
wall limit.

The two seeds and round counts are search parameters selected on
proofs from the alternate axiom. Equal summary metrics can hide different
paths. The same sequence can run as separate passes, each reading the
previous output. These are the counts for a 62-step proof.

| Arguments | Rewrites | Lemmas | NAND peak | Prefix size |
|---|---:|---:|---:|---:|
| Input | 62 | 16 | 32 | 1206 |
| `--refine-peak` | 66 | 21 | 16 | 958 |
| `--joint 18` | 65 | 20 | 18 | 953 |
| `20000 103 --lemmas 69` | 68 | 11 | 57 | 1638 |
| `--auto` | 62 | 14 | 34 | 1140 |
| `10000 161 --lemmas 62` | 62 | 11 | 38 | 1302 |
| `--auto` | 61 | 15 | 34 | 1113 |
| `--auto-peak` | 65 | 20 | 16 | 983 |
| `--auto` | 61 | 16 | 25 | 1033 |

The final two passes reduce the peak while recovering the shorter length.
The search gives an upper bound on the shortest proof.

### Exchanging equal-length paths

The ordinary build can refine an existing short proof in one run with
`--refine`. The variant `--refine-peak` keeps the smallest NAND peak
reached during the same search. On a 62-step proof at NAND peak 32 the
first returns 62 rewrites at peak 25 and the second 66 rewrites at
peak 16.

Each round runs the deterministic peak reduction and extraction
from `--auto-peak`, selects paths jointly and exchanges lemmas with
the term bound relaxed. Repeat only if the rewrite count, peak rank
or total prefix size improves in lexicographic order. The peak-first
record also considers intermediate proofs, including those before
the term bound was relaxed.

The ordinary C build accepts `--exchange`. It reuses subterm extraction
and critical-pair mining, allowing two-step joins even when the old
segment has only two steps. A tie can redirect several citations to the
same new lemma. Compact the complete proof before comparing it. Accept
the first strict rewrite saving, or select the best tie by NAND peak,
number of occurrences of that peak and total prefix size in that order.
Repeat until none of these measures improves.

A full exchange can revisit the same candidate and the same sequence
of terms after other rows change. The search reuses a failed match
across rounds only for that exact sequence and the same two equation
faces, in either orientation. It numbers earlier equations by their
faces and records which of them contributed edits to the failed
search. A two-step path uses the candidate and only one other rule.
If a later round adds a rule, it suffices to search blocks containing
edits by a new rule. Even on a complete miss, the original steps use
the current citation numbers.

This works because exchange considers tied edges. A search which
changes no route found no eligible edge, even on a segment the final
path would skip. A successful search always runs again. The cache
lasts for one call with fixed bounds. A full table or a collision
can force a fresh search. The bounded two-round variant skips the
cache.

On another 62-step proof at NAND peak 27, two exchanges reduce the total
prefix size from 1,092 to 1,076 and then 1,066 without changing the
rewrite count or the peak. The peak pass then reaches 66 rewrites and
21 lemmas at peak 16, against 67 rewrites after the first exchange alone.

The 66-step proof also supports a choice of term bound with
`--joint PEAK`. Each row starts from that proof. These counts are
attained upper bounds.

| NAND cap | Rewrites | Lemmas |
|---:|---:|---:|
| 16 | 66 | 21 |
| 18 | 65 | 20 |
| 22 | 64 | 19 |
| 24 | 63 | 18 |
| 25 | 62 | 17 |

### Optimal NAND peak

A 57-step proof can trade one
extra rewrite for a reduction from 45 to 26 NANDs in the largest
term. Two extra rewrites bring the peak down to 24. Run `--auto-peak`
once, then start each `--joint` search from the same output.

| NAND cap | Rewrites | Lemmas | Prefix size |
|---:|---:|---:|---:|
| 24 | 59 | 18 | 975 |
| 26 | 58 | 17 | 990 |
| 45 | 57 | 16 | 1085 |

Starting with an earlier 61-step proof reaches smaller terms.
These are attained counts from that input. Only the minimum NAND
peak has a proof of optimality.

| NAND cap | Rewrites | Lemmas | Prefix size |
|---:|---:|---:|---:|
| 16 | 65 | 20 | 983 |
| 18 | 64 | 19 | 978 |
| 22 | 63 | 18 | 993 |
| 24 | 62 | 17 | 1006 |
| 25 | 61 | 16 | 1033 |

No proof in this format from the alternate axiom can use fewer than 16
NANDs in every term,
even with arbitrarily many lemmas and rewrites. The count is for
trees, with repeated subterms counted at each occurrence.

Write `(xy)` for NAND and orient axiom A from left to right.
Put `W = (ba)`, `V = (Wa)`, `U = (aV)`, `E = (ca)` and `D = (bE)`.
The rule contracts `(UD)` to `b`. Every contraction strictly decreases
size. With arbitrary terms substituted for the letters, the left
side has size `6 + 4|a| + 2|b| + |c|`.

Consider two possible contractions. The only proper nonvariable
positions in the outer pattern are U, V, W, D and E. Rename the
inner pattern's letters to x, y and z, and mark its parts with
primes. Unify each position with `(U'D')`, keeping repeated variables
equal. The sizes below count the entire outer term.

| Position | Necessary equations | Least peak |
|---|---|---:|
| U | `a = U' = E'` forces `x = V'`, which contains x | impossible |
| V | Matching W with U' gives `a = V' = D'`, forcing `y = W'`, which contains y | impossible |
| W | `b = U'`, `a = D'` | 20 |
| D | `b = U'`, `c = y`, `a = E'` | 16 |
| E | `c = U'`, `a = D'` | 17 |

For example, the D overlap costs `6 + 4*1 + 2*3 + 0 = 16` when
x, y and z are letters. Substitution cannot lower any of the counts.

We checked these five entries with the proof checker's unifier on two
independently renamed copies, and that T1 has distinct irreducible sides.

When the largest term occurs just once, the C peak pass computes
the smallest proper overlap using its ordinary unifier and instance
builder. Unbound variables become single leaves. The minimum size
is 33 prefix symbols, or 16 NANDs. At this size and multiplicity
one, neither part of the peak score can improve. Skip that mining
pass and leave subsequent rewrite minimization enabled.

Below 16, contractions at the same position agree and disjoint
contractions commute. A nested contraction must occur inside a
substituted variable. After taking the inner step, repeat it at the
same place in each other copy of that variable, then contract the
outer pattern. Taking the outer step first reaches the same result
after performing the inner step in the surviving b if necessary.
All these steps decrease size. Thus any two immediate reducts can
be joined. Induction on size gives a unique normal form below 16.

This also covers the use of lemmas whose expanded proofs might be
large. Induct on the order of the proof rows. If the two sides of an
earlier equation reduce to a common term, the same reductions work
under substitution and in a surrounding context. Both paths only
shrink, so they stay below 16 whenever their starting terms do.
Consequently either direction of each cited equation preserves the
unique normal form. Every row must therefore have joinable endpoints.
But the endpoints `((aa)(aa))` and `a` of T1 are distinct and already
irreducible. This proves the lower bound.

### Compaction and lemma count

Append `--reroute` to a positive walk with no other options or with
`--compact` to give a new overlap another chance. When the candidate
adds a lemma and ties the rewrite count or exceeds it by one, try
lightening its two-step paths and rerouting existing citations before
deciding whether to accept it. This costs more per candidate.
On a 92-step proof at peak 16 such a pass saves a rewrite by removing an
old dependency. A second one removes a lemma at the same length.

The optional `--compact` pass lets the overlap miner accept a tie
in rewrite count if the new lemma recovers its two steps in the
shortcut search and the total prefix size decreases. It still accepts
a shorter proof immediately. An optional positive pass count repeats
the operation until the budget runs out or neither rewrites nor prefix
size improves. A further positive argument selects the prefix ceiling
for a subsequent diversification walk and final overlap pass.

Starting from 18 lemmas in 88 rewrites, three compaction passes reach
1,738, 1,718 and 1,692 prefix symbols. The walk and final overlap pass
then reach 87 rewrites. The walk also accepts `--lemmas REWRITES`. It minimizes
auxiliary equations first, then rewrites, then total prefix size.
The axiom and three required goals are excluded from the lemma count.
The bound must cover the input. Intermediate moves can exceed it, but
every saved proof must fit. This mode reuses the walk's inlining and
compaction and skips the overlap pass, which can introduce new lemmas.

The walk finishes by trying to reroute all uses of each remaining
lemma under the same limit. On an 89-step proof it
reduces 20 lemmas to 18 in the walk and to 15 after rerouting, still
at 89 rewrites.

An optional prefix-size ceiling after the rewrite limit diversifies
ties in both lemma and rewrite counts. Only ties use this ceiling.
From an 88-step proof one such run reaches 13 lemmas in 90 rewrites,
and 14 lemmas without the ceiling.

Fewer lemmas cost rewrites. Successive runs from an 87-step proof with
the default build gave the following counts.

| Lemmas | 18 | 15 | 14 | 13 | 12 | 11 | 10 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Rewrites | 87 | 87 | 88 | 89 | 91 | 94 | 99 |
| Peak NANDs | 29 | 38 | 40 | 40 | 40 | 45 | 45 |

Another route reaches eight lemmas in 109 rewrites. Proofs with seven
lemmas or fewer need larger terms than the default build allows, and
those with five or fewer also need longer rows. The wide build reaches seven lemmas in 126 rewrites. For six
lemmas in 133 rewrites, the first walk needs up to 255 NANDs in temporary
terms so that it can inline an earlier lemma at all four of its uses. The
result fits the wide build again. For five lemmas one row grows to 73
steps, which needs `ATP_SHORTEN_LONG`. Further walks shorten that proof
from 199 to 184 rewrites.

The deterministic `--inline REWRITES` pass tries each lemma
from the same starting proof. It expands citations with the existing
compactor, erases loops, then compacts again. Within the budget it
prefers fewer lemmas, breaking ties by rewrite count. If no candidate
improves either measure it keeps the input. A budget below the input
length is invalid.

With `ATP_SHORTEN_TERMS=256` and `ATP_SHORTEN_PEAK=255`, removing one
lemma from the 184-step proof expands five citations and gives four
lemmas in 395 rewrites. T3 grows to 182 steps and T2 to 109. Larger
builds keep the overlap cache off the stack.

### Random walk

The arguments are the number of moves and the random seed.

~~~sh
./search 2000 148133 < proof.md > result.md
~~~

Search derives two-step equations by unifying overlaps, reorders independent
chains, expands lemma uses and removes unused or single-use lemmas where
possible. Local moves join symbolic one-step neighborhoods by unification
with an occurs check. Equal-cost moves can change the intermediate term.
Matching and unification scan the common prefix once. Each NAND
consumes one open position and adds two. Each leaf consumes one.
At a mismatch the unifier resolves bindings before descending into
substituted compounds, then resumes at the next original sibling.
Matching skips positions where the remaining input cannot contain
the pattern or the replacement already exceeds the available space.

To start before diversification, give the walk a third argument,
a positive prefix-size ceiling for accepting equal-length moves.
This keeps the rewrite count primary while letting the walk change
term size in either direction. A shorter proof is always accepted.
When the length ties, the result may have larger terms than the input.
This mode restarts every 64 moves, shuffles every eight and runs
the overlap pass after the walk. Reproduction requires the same
input order as well as the same random seed. On an 89-step proof with
1,769 prefix symbols, 59,000 moves with a ceiling of 1,900 led to 88
rewrites. The longer intermediate proof used 1,847 symbols.

During a random walk, a row keeps its equation even when its proof
changes. The walk gives each original row a stable number. For each
pair of segment endpoints it can then reuse two-step paths found with
the same or a larger set of available equations. This works even for
an empty set of paths. A cache hit requires both full endpoint terms
to match. The walk drops paths that cite a missing row or repeat the
current middle term, then restores the order of the two edit loops
before drawing a sample. This preserves the random sequence across
row shuffles and restarts. The cache holds 1,024 endpoint pairs.
More than 12 paths for a pair triggers full enumeration on each visit.

The shuffle simulates adjacent swaps on row numbers and applies the
final permutation to rows and signed citations once. A restart copies
only the live part of each row. When a tied move leaves the saved proof
unchanged, the walk skips the copy.

By default one overlap pass precedes the random moves. It tries each candidate
alone and together with an earlier rule in either order. The earlier
rules' one-step results are cached for each endpoint. Fixed symbol
masks filter 64 possible joins at a time before unification.
One backwards pass over a prefix term also caches the number of symbols
in every subtree. A rewrite position must hold at least the pattern
and leave room for at least the replacement. The matcher uses the
same lengths to skip bound subtrees and compare repeated variables.

The overlap miner also checks which edit positions could possibly
connect two terms. It compares each cached right edit with the left
term, skipping subtrees that a fresh variable can absorb. A left
rewrite must cover every remaining disagreement. A subtree occupies
one interval in prefix order, so testing its two extreme disagreements
suffices. The resulting bit masks cover all depths and keep the
original rule order. They use at most 8 MiB per pass. The miner
uses the fixed-symbol index alone for any remaining rows.

Before unification, the miner checks the common rigid prefixes and
suffixes with the same test as rerouting. If it already has a two-step
bridge, neither edit in a better bridge can be as large as the current
middle term. Instantiating variables can only maintain or increase
term size.

When the only possible improvement from an endpoint replaces two
steps by one, the miner checks the two terms directly with the
replay matcher. Both sides must fit at the same position and share
one substitution. The matcher scans its bindings directly because
they can point into either endpoint. At a term bound or when a
two-step tie could improve the peak, the usual edit search applies.
For each trial equation a backwards shortest-path pass chooses
disjoint replacements in each chain. This path optimum is local to
one chain with fixed rewrite costs. The search accepts the first
strict improvement after charging the new equation and pruning
unused dependencies.

Rerouting can improve a proof without any further change from mining
or lightening. If the next round reaches the same proof after
rerouting, the deterministic miner has already exhausted it. The
comparison checks every ordered equation, intermediate term and
signed citation.

### Recomputing substitutions along a chain

A fixed sequence of rewrite positions can support many proofs. An
intermediate substitution chosen by the first search may force extra
steps later. The [`--lift` pass](../../tools/atp_shorten_lift.c) applies
narrowing at the observed positions instead. Build the C search with
`ATP_SHORTEN_DISCOVER` to enable it.

For each step, embed a fresh copy of the signed equation at its tree
position. Use one fresh variable for each sibling on the way back to
the root. That variable is shared across the two sides of the step.
For example, applying `(ab) = a` in the right child of a left child
gives `((x(ab))y) = ((xa)y)`. The next step uses a separate set of
variables. Unify consecutive sides with the ordinary occurs check.

For a lemma, leaving the two ends open may produce a stronger statement.
Keep it only when the old equation is a simultaneous instance of the
new one. For example, the common subterm `((ab)a)` in a lemma of an
87-step proof from the original axiom
can be replaced with `(ba)` throughout the statement. All its later
uses still replay. Goal endpoints remain fixed.

Try deleting up to three steps, including nonadjacent ones. For each
possible split of the survivors, unify from the left endpoint forward
and from the right endpoint backward. Close the gap directly or try
one earlier equation in either direction at the root or at a position
used in that row. Reconstruct the concrete intermediate terms and
replay every signed citation before discarding identity steps. Remove
loops and charge the compacted proof, breaking ties by peak size,
frequency at the peak and total prefix size. A strict reduction in
length starts another pass. The search considers rows of at most 18
steps, uses the build's existing term and variable limits and tries at
most 2,097,152 inserted equations across all passes.

On the 87-step proof this gives 85 rewrites. One lemma
drops steps 2, 10 and 14 of its original 14-step derivation and
inserts one new application of another after step 1. Its 12 new steps have
different substitutions even where the signed citations survive.

### Reusing part of a lifted lemma

A chain can contain a stronger lemma than either of its endpoints
suggests. With `--lift --joint`, first run the ordinary lifting pass.
Then leave out the first or last step of each lemma in turn. Lift the
remaining steps with both ends open. Keep a generalization only if the
two original ends of that fragment match under one substitution. The
host lemma now costs two steps, one application of the new equation
and the step set aside. Later rows can use different instances of the
new equation.

To look for another use, strip the common context from terms two
steps apart in a later row. Treat the two remaining subterms as a
conjectured equation. Compute a shortest path using the existing
edges and one or two applications of the conjecture. The two-step
edges use the same bidirectional join as the walk. Break ties by
the number of new citations. Try to prove the conjecture only if the
path saves a step and uses it at least three times.

Follow the proposed citations backwards from all targets. In the
bidirectional search, withhold the rules made redundant by the new
path. If at least three steps are available in the budget for the
conjecture, search for a proof of up to four steps from the surviving
earlier rows. Replay each signed step, compact the proof and keep a
strict reduction. A successful exchange triggers another lifting pass.
Finish by choosing routes jointly across rows.

The search also tries the same replacements before splitting any
lemma. Each trial row has at most 18 steps and each conjecture has at
most 18 prefix symbols across its two sides. One invocation considers
up to 1,024 pairs of terms and 32 bidirectional searches with at most
8,192 entries on each side. These limits make the search incomplete.

In an 88-step proof from the original axiom, one lemma takes 13 steps.
Generalizing its last 12 gives a new equation. This initially costs one
extra step. A later lemma can then cite a single further equation three
times, whose four-step proof uses the new one, and two older lemmas
disappear. Together the four old rows cost 23 steps before the change
and the four that replace them 22 afterwards, which leaves 87 rewrites.

### Proving commutativity through a shared law

[Selecting paths and argument orders together](#selecting-paths-and-argument-orders-together)
only reorders children in rows that follow commutativity. The rows
before it keep their fixed argument orders. The
[`--swaps --pivot` pass](../../tools/atp_shorten_pivots.c) looks for a
law on that side which both the proof of commutativity and later rows
can use.

Mine laws from the rows before commutativity with the same overlaps
that prepare the search for T3. Take the laws with at most 14 prefix
symbols across their two sides. Keep one if citing it inside the proof
of commutativity saves at least as many steps as its own derivation
costs. Insert this pivot, then move every row that commutativity no
longer needs behind it. Those rows become optional and their children
can be reordered.

Later rows rarely want the pivot exactly as mined. For each NAND in
either side, add an optional row that applies the pivot and exchanges
the two children of that node. Try one such row at a time. The path
search then chooses citations and argument orders for all later rows
together. It may return a proof as long as the input, because lifting
and joint rerouting of that proof can still save a step. Stop at the
first shorter proof. Otherwise keep the smallest total prefix size
among equally short proofs. If no pivot helps, try the new row order
by itself.

One path search uses at most 40,000 solver conflicts, and one
invocation at most 24 insertions and 320,000 conflicts in total. The
order of trials is fixed, so a run is reproducible. Running out of
conflicts proves nothing about shorter proofs.

In the 87-step proof, two rows take eight steps to reach
commutativity and two others take four more. The pass mines
`a = (((bc)a)(ac))`. Commutativity now takes three steps from there. One
exchange gives `a = ((a(bc))(ca))`, which replaces two of the old rows.
The new rows cost 11 steps where the earlier four cost 12, which leaves
86 rewrites.
On the alternate axiom the pass keeps 57 steps and lowers the total
prefix size of the timed proof from 1,141 to 1,117 symbols.

### Choosing lemmas and paths together

The passes above change one lemma or one row at a time, or keep the set
of lemmas fixed. The [`--choose` pass](../../tools/atp_shorten_choose.c)
picks the lemmas, a path for each of them and their order in a single
step.

The pool starts with the laws of the proof. It also takes every stretch
of two or more rewrites from every row and lifts it to its most general
law. A child that no rewrite of the stretch touches is dropped, as long as
each step still follows from its rule. A law
that the proof already has gets the stretch as another path. A new law
enters the pool if citing it once per row saves at least the cost of its
own proof and helps two or more rows. The best ones enter first until
the pool has 62 laws.

Unrelated rewrites can stand between the parts of a shared stretch. So
the pass first moves each rewrite of a row as far as it goes in both
directions, past neighbors that work with the same rules in either
order. It keeps up to 16 orders of a row, looks for stretches in all of
them, and counts for each law and row the order where the law saves
most. If that is not the original order, it joins the pool as another
path. On 400 proofs this made 74 results shorter and none longer.

If the result has as many rewrites as the input, the pass tries once more
with a larger pool. Two rewrites in a row can often go from the same first
term to the same last one through a different term in between. Such a path
is no shorter, but its stretches differ, so it can show a new shared law.
The second try adds up to four of these paths for each pair, those with
the smallest middle terms, and keeps up to 64 paths of a row. It saved
rewrites on 7 of 200 proofs from the original axiom and on none of 200
from the alternate. No result got longer. With the larger pool from the
start one of the 400 did.

Any piece of a path up to eight rewrites long may be replaced by one or
two rewrites with other laws of the pool. The
[solver](../../src/cdcl/solve.c) gets one variable for each law, for
each replacement and for the order of each pair of laws. A law that is
used needs a complete path. A path needs its laws, and they must stand
before it. The targets are always used. A counter over the rewrites of
all paths bounds the total, and the pass lowers this bound until the
solver finds no further proof or reaches 40,000 conflicts. If it
finishes, nothing in this pool is shorter. That says nothing about laws
outside the pool.

Many choices have the same number of rewrites. The pass compares up to
16 more, each with a different set of laws. It rebuilds every proposal
from its laws and their order. For each row it takes the path with the
fewest rewrites, then the smallest terms. Lemmas start at their shorter
side, because the last term of a row does not count toward the total
prefix size. Every rebuilt proof replays before it can replace the
input. An equally short proof is returned if its terms are smaller.

The new laws are what makes the pass useful. On 200 proofs from the
original axiom the exact choice without new laws was shorter than the
result of every other pass once, and with new laws 13 times.

#### Joining two proofs

`--choose FILE` reads a second proof of the same problem and makes one
choice from the parts of both. Lemmas of the second proof that the first
one lacks join the pool. A law is the same if it agrees up to the names
of its variables and its direction, whatever its lemma is called. A law
that both proofs have gets both paths. The result never has
more rewrites than the shorter input.

The solver works on the longer proof with the parts of the shorter one
added, because that finds a shorter result much sooner. A good partner is
a different proof, not a short one. Results of searches with different
peak limits are worth joining, while variants of one proof rarely help
each other.

FILE may also be a proof of commutativity alone, from the same axiom. Its
lemmas and its path to `(ab) = (ba)` join the pool, and the first proof
stays in front. A join does not try the larger pool.

### Searching over the order of the passes

The passes above depend on each other. One can keep the number of
rewrites, or make the terms larger, and still open a shorter proof to
the next. [`--passes ROUNDS JOBS WIDTH LIMIT`](../../tools/atp_shorten_order.c)
searches over their order. Each round applies every pass to the WIDTH
best proofs of the previous round. Fewer rewrites come first, then a
smaller total prefix size. Proofs that agree in both numbers are often
variants of each other, so a round expands only the first of them. When
a round has too few new proofs, the best older ones fill the places. Each
expanded proof is also [joined](#joining-two-proofs) with the best proof
so far and with the best three of the same round. The result is the best
proof of all rounds. Only ROUNDS is required. By default the search runs
one pass at a time, expands one proof per round and has no limit.

~~~sh
./discover --passes 5 8 20 < proof.md > shorter.md
~~~

The passes that led to the result go to standard error, each with a
number. A pass that does not continue from the line before names its
input, and a join names its second proof.

Each pass runs in a child process through the normal entry point, so it
gives the same bytes as a separate invocation. JOBS sets how many
children run at once. It changes only the time. The passes are `--auto`,
`--auto-peak`, `--choose`, `--exchange` alone and with `--bounded`,
`--lift` alone and with `--joint`, and `--swaps` alone and with
`--joint`, `--paths`, `--pivot` or `--windows`. The alternate axiom adds
`--escape` alone and with `--paths` or `--bounded`. From the original
axiom these three take up to minutes, so the search leaves them out.

LIMIT is a number with a unit:

- `12s` limits the processor time of all passes on the way to a proof.
  A pass that both inputs of a join depend on counts once.
  A proof beyond the limit is neither expanded nor returned. This is how
  to look for an order that fits a time budget. The measured times differ
  between runs, so such a search need not repeat exactly.
- `16nand` limits the number of NANDs in the largest term, and `25bool`
  limits the peak of the reversible Boolean score. The result has the
  fewest rewrites among the proofs within the limit. A shorter proof
  above the limit can still lead to it, so every other place in a round
  is open to all proofs. A Boolean limit also adds the `--boolean` pass.

If no proof meets the limit, the search fails.

A good order often passes through longer proofs, which a search of width
one rarely expands. A small change to one pass can lead the same search
to a different result. Compile with `-DORDER_JOINS=0` to search without
joins.

### Searching one part of a proof

A pass sees the whole proof at once, and most passes return only a proof
that is at least as short. So a search settles where no single pass
helps. Two options change what a pass sees.

`--part=CUT,BEHIND,SEED` in front of a pass restricts it to
[one side of a cut](../../tools/atp_shorten_parts.c). SEED first puts the
rows in a random order in which every law still stands before its use.
Zero keeps their order. The cut comes after row CUT, where the axiom is
row 1. A CUT of zero works on the whole proof.

- With BEHIND 1 the pass works on the rows behind the cut. Each law in
  front of it is a single step that the checks take as given. Only that
  exact statement is given. An instance has to cite the row.
- With BEHIND 0 it works on the rows in front. They must prove the laws
  that the rows behind them cite. A goal behind the cut stays as a given
  step, because every proof needs its goals. The given goals come last,
  so a law in front cannot cite one of them.

Afterward the other rows return, and the whole proof replays from the
axiom before it is printed. A short part leaves more room in the pool of
`--choose` and in the bounded searches of the other passes, and it takes
less time.

`--vary` looks for other laws instead of a shorter proof. It builds the
same pool as [`--choose`](#choosing-lemmas-and-paths-together) and asks the
solver for a set of laws that leaves out at least one lemma or adds a new
one. The result may have up to two more rewrites. SEED sets that allowance
and the solver's first guesses. The pass keeps the best of three answers.

### Growing a set of proofs

`--explore SECONDS JOBS LIMIT` applies
[random passes to random parts](../../tools/atp_shorten_explore.c) of a
growing set of proofs. Standard input holds one or more proofs of the same
problem, one after the other. Each step draws 24 proofs of the set and
takes the best by its number of rewrites, with a penalty that grows with
the number of times its set of laws was expanded. One step in ten joins
two proofs, and one in twenty applies a pass to a whole proof. All others
apply a pass to a part. About two passes in five are `--vary`. A result
enters the set if it is new and has at most four more rewrites than the
best one. Only SECONDS is required. LIMIT must be a time such as `10s`. It
bounds the processor time of all passes on the way to a proof, as in
[`--passes`](#searching-over-the-order-of-the-passes).

~~~sh
cat first.md second.md | ./discover --explore 60 8 > shorter.md
~~~

Every proof remembers how it was made. At the end the search prints the
passes that lead to its result, one per line:

~~~text
NUMBER. --part=CUT,BEHIND,SEED PASS of INPUT REWRITES/SYMBOLS SECONDS s
~~~

INPUT is the number of the pass whose result this one took. It is left out
if that is the line before. A join prints `--choose` and the number of the
second proof. SYMBOLS is the total prefix size and SECONDS the time of the
pass. Pass 0 is the first input proof, and further ones count down from
it. Repeating the passes one by one gives the same bytes. The search
itself depends on the order in which its children finish, so a second run
can take another way.

### Reusing failed reroutes

The two deterministic passes that replace a lemma or shrink intermediate
terms may visit the same pair of endpoints many times. Compaction can
remove rows during a pass. It preserves the equations and relative order
of the survivors. The [index](../../tools/atp_shorten_routes.c) keeps
their initial numbers and translates signed citations back to current
positions after each accepted change.

Generate a term's one-step edits once, with a record of how many prefix
and suffix symbols each edit leaves untouched. A substitution cannot
change a symbol before the first fresh variable or after the last one.
Compare these fixed regions of each left edit with the right endpoint.
If they disagree after a common prefix of length `p`, a right edit that
leaves more than `p` prefix symbols intact cannot join it. The analogous
test from the end bounds the untouched suffix. Intersect both sets of
candidates 64 at a time, keeping their original order. Check overlapping
fixed regions, give the two edits independent fresh variables and run
the usual unifier with its occurs check. A direct replacement still
requires a simultaneous match of both faces.

If a hidden rule prevents an otherwise valid path, record it as a
blocker. A failed search can be reused when the two full endpoint
terms agree and the current visible rules are a subset of the tested
rules minus those blockers. A one-step segment only tested expansions.
Its failure cannot rule out a direct replacement on a longer segment.
Searches excluding a particular intermediate term do not share misses.

The cache holds 128 neighborhoods of at most 512 KiB each. Larger
neighborhoods, a full term table and a target outside the edit bound
fall back to the original search. Encountering a fresh variable without
a mismatch must leave the rest of that side unconstrained.

Two runs per axiom of a single-core FindProof comparison with the
index reproduced the same signed proofs through process exit. A
59-step proof from the alternate axiom took 10.435 and 10.473 seconds. A
92-step proof from the original axiom took 12.590 and 12.657 seconds. These timings
include both solver calls and proof writing. They exclude the separate
strict replay of the native traces and the signed paths.

### Reproving segments with FindProof

On a POSIX host, the optional reproof pass calls the native FindProof
binary directly. It writes temporary TPTP problems in the working directory.
Each problem uses the segment endpoints and exactly the earlier equalities
cited in the segment. Whole chains of at least four steps get three trials
using Waldmeister, multiple normal forms and encompassment demodulation.
Shorter windows decrease in width by two and use Waldmeister. Each trial
has a 300-step and one-second search limit. Use an outer resource guard
for the whole run, since an improvement restarts the scan.

~~~sh
make bin/FindProof
./search --reprove ./bin/FindProof < proof.md > candidate.md
./search 0 1 < candidate.md > replay.md
cmp candidate.md replay.md
~~~

For long proofs, supply a width from 4 to 63 to scan only segments
of that length and return after the first improvement. Passing the
checked output back as input resumes from that proof. A scan without
an improvement returns the same proof. For example, with the wide
build, a four-step segment of T3 in the seven-lemma proof yielded a
two-step lemma used three times. This reduced the rewrite count to
125 while raising the lemma count to eight.

Use `--schedule` in place of `--reprove` to try the
[one-core FindProof portfolio](README.md) once per window.
The child process sets `THVM_ATP_SCHED_MAX_PAR=1` and requests a proof
with a one-second wall limit. The enclosing search still needs its own
resource guard. For example, to try all eight-step windows, stopping
at the first improvement, run

~~~sh
./search --schedule ./bin/FindProof 8 < proof.md > candidate.md
~~~

The trace reader accepts uppercase variable names with digits, up to
15 characters. Repeated occurrences keep the same binding. For a lane
that flattens the goal, the reader rebuilds FindProof's `sFlat` table
from the two ground endpoints of each query. It visits children first,
left before right, and numbers each distinct compound once. It expands
names before matching and skips unknown names or oversized expansions.
The definitions supply no rewrite rules. Every edge still needs a signed
replay against previously proved equations.

When the
schedule supplies a usable lemma, the shortener also tries two-step
joins across longer segments of the current and subsequent chains.
Both ends generate single rewrites. The unifier must produce a shared
middle term. All added lemma derivations count toward the final cost.

FindProof's intermediate equations are candidates only. The shortener
must reconstruct them with the existing rewrite search before citing
them. It tracks both sides of the goal chain, splices matching endpoints
and charges all supporting lemmas after pruning. The local search also
tries replacing all citations of one lemma while excluding that lemma
and its dependents. It finishes by minimizing the intermediate term
of each two-step segment until total input size stops decreasing.

On an 89-step proof the total input size
falls from 1,821 to 1,769 prefix symbols at the same number of rewrites.
Reproof depends on the FindProof build and search limits.

The two-step join first compares fixed symbols at matching tree positions
in the first six levels. A difference in the application bit or either
of the low two letter bits proves a mismatch. A fresh variable leaves its
entire subtree unconstrained. A second check compares up to eight
trailing prefix symbols, stopping at the first fresh variable from
the right in either term. Substitution preserves this common fixed
region even when the terms have different lengths. Survivors still
go through unification.
