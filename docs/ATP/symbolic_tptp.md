# Plan for symbolic TPTP statements

This is a proposed interface. Only the calls in the first section are
available today. The goal is to let a Wolfram Language user write a named
statement once, inspect it, export it to Thousands of Problems for Theorem
Provers (TPTP) syntax, and give the same expression to FindProof.

## What already works

```wl
Needs["Wolfram`Parser`"]
Needs["WolframInstitute`THVMLink`ATP`"]
src = "fof(id,axiom,![X]:f(X)=X). fof(goal,conjecture,f(a)=a).";
problem = TPTPImport[src];
TFindProof[problem]
TFindProof["TPTP" -> src, {"Status", "UsedAxioms"}]
```

The two inputs take different paths. The first uses the parser's
`"Axioms"` and `"Conjecture"` association. The second passes the annotated
text to the clausal solver. See [ATP.wl](../../wl/THVMLink/Kernel/ATP/ATP.wl)
and [Clausal.wl](../../wl/THVMLink/Kernel/ATP/Clausal.wl).

In the Wolfram/Parser source, `Parser/Kernel/TPTP.wl` builds annotated
records with `"Head"`, `"Name"`, `"Role"` and `"Formula"`. Its default
problem view combines hypotheses and axioms, removes names, can strip
outer universal quantifiers and turns a negated conjecture positive.
Type declarations can disappear before parsing. The parser uses string
heads such as `"f"[X_]`, zero-argument constants, patterns for variables,
and built-in logical heads. Name normalization and ordinary evaluation
can erase distinctions needed for export.

The separate `TPTPImport[src, "SZS"]` mode reads status and proof
output in SZS format into a derivation of associations. `TPTPExport`
renders this form. THVMLink's `"ProofSteps"` uses held formulas and adds
bindings and certificates. Its inference fields differ from the parser's.
Neither projection can recover all original statements.

## Proposed public API

Put the syntax heads and import/export definitions in Wolfram/Parser
(context `Wolfram`Parser``). THVMLink consumes them and owns solver and
proof adapters. Use inert heads with string identifiers so terms can be
constructed programmatically and inspected with ordinary list and pattern
operations, even in a kernel with definitions for `X`, `a` or `f`.

```wl
x = TPTPVariable["X"];
a = TPTPFunction["a"];
p = TPTPProblem[{
    TPTPStatement["fof", "id", "axiom",
        TPTPForAll[{x}, TPTPEqual[TPTPFunction["f", x], x]]],
    TPTPStatement["fof", "goal", "conjecture",
        TPTPEqual[TPTPFunction["f", a], a]]
}];

TPTPImport[src, "Symbolic"] === p
TPTPImport[TPTPExport[p], "Symbolic"] === p
TFindProof[p, {"Status", "UsedAxioms"}]
```

Both comparisons should return `True`. The proof should report
`"Theorem"` and cite `"id"`. The writer may normalize whitespace and
parentheses. It must preserve statement order, identifier categories,
roles, scopes and source annotations.

| Construct | Proposed public form |
| --- | --- |
| Ordered inputs | `TPTPProblem[{items...}]`, `TPTPInclude[path, All or names]` |
| Annotated input | `TPTPStatement[language, name, role, body, source, info]` with the last two fields optional |
| Terms and atoms | `TPTPVariable`, `TPTPFunction`, `TPTPPredicate`, `TPTPNumber`, `TPTPDistinctObject`, `TPTPDefined`, `TPTPSystem` |
| Logical constants and equality | `TPTPTrue`, `TPTPFalse`, `TPTPEqual`, `TPTPUnequal` |
| Connectives | `TPTPNot`, `TPTPAnd`, `TPTPOr`, `TPTPImplies`, `TPTPReverseImplies`, `TPTPEquivalent`, `TPTPXor`, `TPTPNand`, `TPTPNor` |
| Binders and types | `TPTPForAll`, `TPTPExists`, `TPTPTyped`, `TPTPDeclaration`, `TPTPType`, `TPTPProductType`, `TPTPFunctionType` |
| Higher-order syntax | `TPTPApply`, `TPTPLambda`, `TPTPChoice`, `TPTPDescription`, type quantifiers |
| Proofs and annotations | `TPTPDerivation`, `TPTPInference[rule, info, parents]`, `TPTPFile`, `TPTPIntroduced`, `TPTPReference`, `TPTPGeneralTerm` |

For example, the clause `cnf(c,negated_conjecture,f(a)!=a).`
has body `TPTPUnequal[TPTPFunction["f", a], a]` and retains its role.
An inference can cite it with `TPTPReference["c"]`. Numeric statement
names are integers, quoted numeric words are strings. Keep numeric term
tokens as strings inside `TPTPNumber` so rationals and reals retain their
syntax. A quoted user symbol named '$true' must remain distinct from
`TPTPTrue`. Do not intern source names as Wolfram symbols.

## Implementation and release gates

1. **Inventory the grammar and freeze examples.** In Wolfram/Parser, map
   every supported grammar action to a public expression, export rule and
   example. Start with clause normal form (CNF) and first-order formulas
   (FOF). Add fixtures for quantifier scope, repeated variables, tautologies,
   quoted punctuation, includes with selectors and every accepted role.
   Check the minimum supported paclet version as well as the development
   checkout. Keep existing import and SZS outputs under regression tests.
2. **Implement symbolic import and export in pure Wolfram Language.** Build
   inert expressions in the grammar actions before normalization, type
   stripping, role partitioning or evaluation. Preserve includes by default.
   Resolve them explicitly with a base directory, selectors and cycle
   detection. Validate identifiers, arities, binder lists and legal language
   forms. Return a `Failure` with a statement name and offending part for
   unsupported syntax. Never silently omit a statement. Test parse, export,
   reparse and direct construction for structural equality, including
   `TPTPEqual[x, x]` and two names that normalize to the same spelling.
3. **Connect THVMLink.** Accept `TPTPProblem` in `TFindProof`, validate
   it, serialize once with the shared writer and use the existing
   `"TPTP" -> text` entry. Compare statuses and cited names against the
   corresponding files. Keep the existing association and text APIs.
   Test a signature declaration, typed binders and higher-order application
   as the corresponding grammar families land. Report the first unsupported
   construct for each backend. Update the paclet dependency when the new
   parser version is available.
4. **Share the proof representation.** Read TSTP annotated derivations with
   or without an SZS envelope. Preserve nested inferences, source files,
   parent order, useful information, substitutions and certificates.
   Derive legacy step associations and supported `ProofObject` inputs from
   this representation. Check for missing parents and cycles, then replay
   against the original axioms and goal before and after shortening.
   A parse alone conveys no proof validity.
5. **Publish the constructors with each supported family.** Give every
   exported head a reference page with argument forms, accepted values,
   an executable construction and its printed TPTP. Add a guide indexed
   by grammar spelling, a tutorial building the example above, a typed
   example, a derivation example and links from `TPTPImport`, `TPTPExport`,
   `TFindProof` and `TShortenProof`. Run the parser tests, THVMLink
   integration tests, documentation lint and example evaluation before
   release. Mark unimplemented families explicitly in the support table.
