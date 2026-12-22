# Emit snapshots

Commit-tracked snapshots of what `TAOTEmit[name]` produces for canonical
def shapes. Diff across emitter commits to see what changed without
having to re-run the WL kernel.

| File | Pattern | What it exercises |
|---|---|---|
| `identity_lam.c` | `TLam[x, x]` | minimal scaffolding (FN_<name>, par_<name>_entry, dispatch, register); the body is returned as a term, since it is no dispatch |
| `tree_sum.c` | `sum(leaf{v}) = v; sum(node{l, r}) = sum(l) + sum(r)` | dead-arm pruning (CTR-only chain), multi-LAM CTR destructure, sibling-pair `TOp2(+)` -> `R_SPLIT` + cont, OP2 fold cont with `lv + rv` constant-folded from OP_ADD |
| `tree_build.c` | `build(0, x) = leaf{x}; build(d, x) = node{build(d-1, x), build(d-1, x)}` (Bend2 reference shape) | sibling-pair `TCtr2` -> `R_SPLIT` + cont (cont wraps in `aot_make_ctr2(2, c0, c1)` for `node{l, r}`), 2-arity self-call, dups of `dd` and `x`, each used twice |

## Regenerate

```
bash docs/core/aot_emitted_examples/_gen.sh
```

Each example runs in a kernel of its own, so every program is def 0.

## Variables used twice

A lambda whose body uses its variable more than once is built with a dup: each
use is one side, `TAG_BJ0` or `TAG_BJ1` in the stored def. The emit turns a side
into `aot_dup_side(TAG_DP0 or TAG_DP1, label, &dup_K_loc, body)`. A number,
eraser or reference is copied; the two sides of anything else share one heap
cell, made by the side emitted first. A dispatch reduces an input that is no
constructor or number yet, so one behind a dup reaches the tag check.
