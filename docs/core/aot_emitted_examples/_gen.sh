#!/usr/bin/env bash
# docs/core/aot_emitted_examples/_gen.sh
#
# Regenerate the emit snapshots in this directory, each from a fresh
# kernel, so that every program is def 0.
#
# Run from repo root:
#     bash docs/core/aot_emitted_examples/_gen.sh
#
# Refresh after any non-trivial change to src/aot/emit.c.

set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

OUT_DIR="docs/core/aot_emitted_examples"

emit_one() {
    local name="$1" wl_def="$2" header="$3"
    local out="$OUT_DIR/$name.c"

    echo "  emitting $out"

    local body
    body=$(wolframscript -code "
        PacletDirectoryLoad[\"wl/THVMLink\"]; Get[\"WolframInstitute\`THVMLink\`\"];
        TInit[];
        TDef[\"$name\", $wl_def];
        WriteString[\"stdout\", TAOTEmit[\"$name\"]];
        Exit[]
    ")

    local commented_header
    commented_header=$(printf '%s\n' "$header" | awk '{print "//" ($0 == "" ? "" : " " $0)}')

    cat > "$out" <<EOF
// docs/core/aot_emitted_examples/$name.c
//
$commented_header
//
// Regenerate via: bash docs/core/aot_emitted_examples/_gen.sh

$body
EOF
}

# 1. identity_lam -- smallest possible AOT'd def
emit_one "identity_lam" \
    "TLam[x, x]" \
    "Identity (id : a -> a).  Smallest possible AOT'd def.

Shows:
  - the FN_<name> constant
  - par_<name>_entry as the only function (no conts)
  - aot_program_<name>_dispatch + aot_program_<name>_register
  - the value fallback: the body is no dispatch, so the program
    returns it as a term"

# 2. tree_sum -- TOp2 sibling SPLIT on distinct destructured children:
#    each sub-call uses its own binding, so no variable is duplicated.
emit_one "tree_sum" \
    "TLam[t, TMatChain[
       <|0 -> TLam[v, v],
         1 -> TLam[l, TLam[r, TOp2[\"+\",
                              TApp[TRef[\"tree_sum\"], l],
                              TApp[TRef[\"tree_sum\"], r]]]]
       |>,
       TLam[ig, TEra[]]
     ][t]]" \
    "tree_sum: collapses a binary tree of NUM leaves into the sum.
Bend2-style:
  sum(leaf{v})    = v
  sum(node{l, r}) = sum(l) + sum(r)

Shows:
  - dead-arm pruning (CTR-only chain)
  - leaf arm: TLam[v, v] -> args[0] inlined directly
  - node arm: TLam[l, TLam[r, ...]] -> binds l = term_ctr_at(dv, 0),
    r = term_ctr_at(dv, 1) (multi-LAM CTR destructure)
  - sibling-pair TOp2 -> aot_alloc_cont + aot_make_split
  - OP2 fold cont: lv + rv constant-folded from OP_ADD
  - dispatch table: FN_tree_sum + CONT_tree_sum_0

Pairs with tree_build below; together they're the canonical
fork-friendly workload Bend2 uses to demo MT scaling."

# 3. tree_build -- TCtr2 sibling SPLIT + node{} cont, with `dd` and `x`
#    each used twice in the node{} arm and so duplicated.
emit_one "tree_build" \
    "TLam[d, TLam[x, TMatChain[
       <|0 -> TCtr[1, x]|>,
       TLam[dd, TCtr[2, TApp[TApp[TRef[\"tree_build\"], dd], x],
                         TApp[TApp[TRef[\"tree_build\"], dd], x]]]
     ][d]]]" \
    "Bend2-style tree builder.  Returns a binary tree of depth
args[0] = d, with leaves carrying args[1] = x.  Source matches
Bend2's compiled parallel tree sum's
\`build\` def (same fork shape, different surface syntax).

Shows:
  - default-arm TLam destructure (binds \`dd\` to dv -- the
    matched value, since this is the chain's catch-all)
  - sibling-pair TCtr2 -> aot_alloc_cont + aot_make_split,
    cont wraps in aot_make_ctr2(2u, t->args[0], t->args[1])
    (the \`node{l, r}\` reassembly)
  - 2-arity self-call via aot_make_task(FN_tree_build, ...)
  - variables used twice: \`dd\` and \`x\` each become the two
    sides of a dup.  aot_dup_side copies a number and gives the
    two sides of anything else one shared cell (dup_K_loc)
  - the dispatch reduces an input that is no constructor or
    number yet, so one behind a dup reaches the tag check"

echo
echo "done -- regenerate any time with: bash docs/core/aot_emitted_examples/_gen.sh"
