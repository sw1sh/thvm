# Checking proofs from large first-order axiom files

A refutation from a subset of the axioms also refutes the full set.
FindProof can use this fact when a proof cites only a few formulas in
a large untyped first-order (FOF) include or a few clauses of a large
clause normal form (CNF) original. The checker still reads the entire
file. It parses the cited formulas and any conjecture into terms and
keeps their original roles.

## Many small axiom files

The ordinary reader shares a 64 MiB budget across the original and its
includes. Normally at most 512 includes can be read. For a flat FOF
library the checker counts the whole, unselected includes at the start
of the problem and allows up to 1,024 direct reads. The root must fit
in 1 MiB and have local FOF records after the includes. This larger
file count excludes nested directives and other formula languages.
Repeated files still consume their full size and one read each.

## One large axiom file

If a single include exceeds 64 MiB, the checker can scan the open regular
file that triggered the limit. The problem must contain one unselected
include, optional local FOF axioms and one final FOF conjecture.
All local formulas are retained. The included file must be a flat
sequence of FOF axioms. The combined size is at most 512 MiB.
The problem file and the retained formula text are each limited to
1 MiB. Proofs may have at most 256 records, with explicit sources for
the input steps.

The scanner reads 128 KiB at a time and carries an unfinished record,
quote or leading comment across a read. Each record must fit in less
than 128 KiB. Short reads, extra bytes, embedded zero bytes, incomplete
records, unsupported directives or an expired deadline stop the scan.
A failed read cannot switch to another copy of the include.

## One large clausal original

A CNF problem has no conjecture and usually no includes. If the problem
file itself exceeds 64 MiB, the same scanner reads it directly from
the opened regular file. It must be a flat sequence of CNF records
with the roles axiom, hypothesis or negated_conjecture. Any include,
other formula language, other role or extra annotation field stops the
scan. The bounds are the same: 512 MiB of input, less than 128 KiB for
each record, 1 MiB of retained clauses and 256 proof records.

Every input step of the proof must be a CNF record with an exact
`file(path, name)` source. The cited record must declare the same
role. A hypothesis cited as an axiom is not accepted here.

## Citation and freshness checks

Each cited name must identify one record with the requested role
across the local premises, conjecture and included library, or in the
clausal original.
A duplicate cited name, a missing name or a change to the cited body
prevents successful replay. The remaining records are checked for
their header, delimiters and names. The checker does not construct
their formulas or claim to validate the syntax of every unused axiom.

If an omitted record mentions a symbol from the proof, that symbol
must occur in a retained formula too. This lets ordinary freshness
checks see any collision with a proposed Skolem or definition symbol.
Every double-quoted object used in the proof must occur in a retained
formula. The checker records that the problem is only partially
materialized, so it cannot use absence from the subset as evidence
against a citation. This shortcut applies to refutations. It cannot
establish satisfiability of the full problem.

Run `bash tests/atp/native_fof_stream.sh bin/FindProof` and
`bash tests/atp/native_cnf_stream.sh bin/FindProof` to exercise both
strict profiles. The largest sparse-file tests need a file size
limit above 512 MiB for the fixtures. The checker itself runs with a
128 MiB output limit. The scanner is in
`tools/atp_cli/pc_stream_fof.c` and uses the include resolver in
`tools/atp_cli/tptp_include.c`.
