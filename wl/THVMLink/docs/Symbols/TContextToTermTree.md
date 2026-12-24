---
Template: Symbol
Name: TContextToTermTree
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TContextToTermTree
Keywords: [snapshot, term tree, offline, tag names, structure]
SeeAlso: [TContext, TContextSnapshot, TTermExpr, TTermTree, Term]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TContextToTermTree]()[*snap*]</code> gives the nested expression, headed by tag names, of the root term of the snapshot *snap*.

<code>[TContextToTermTree]()[*snap*, *root*]</code> walks from the term *root* instead of the root the snapshot recorded.

## Details & Options

- *snap* is a snapshot made by <code>[TContextSnapshot]()</code>. The expression is read from the cells recorded in the snapshot, so it needs no live runtime.
- The result has the same form as <code>[TTermExpr]()</code> of the term that was snapshotted: each compound cell appears as its tag name applied to its fields and children, such as `"OP2"["+", "NUM"[1], "NUM"[2]]`.
- A cell reached a second time along the same path appears as `"Cycle"[*loc*]`.
- A snapshot taken without a root gives <code>[Missing]()["NoRoot"]</code>.
- *root* is a <code>[Term]()[...]</code> expression, such as a value under `"Root"` or `"Cells"` in the snapshot.
- Input that is not a snapshot returns unevaluated.

## Basic Examples

Snapshot a sum:

```wl
snap = TContextSnapshot[TNum[3] + TNum[4]];
```

Its term tree:

```wl
TContextToTermTree[snap]
```

<!-- => "OP2"["+", "NUM"[3], "NUM"[4]] -->

## Scope

Start from the second cell of the snapshot, a number:

```wl
snap = TContextSnapshot[TNum[3] + TNum[4]];
```

```wl
TContextToTermTree[snap, Term["NUM", "i32", 4]]
```

<!-- => "NUM"[4] -->

---

A superposition shows its label and its two branches:

```wl
TContextToTermTree[TContextSnapshot[TSup[9, 5, 7]]]
```

<!-- => "SUP"[9, "NUM"[5], "NUM"[7]] -->

## Properties and Relations

The tree read from a snapshot equals the tree read from the live heap:

```wl
TReset[];
```

```wl
snap = TContextSnapshot[TNum[3] + TNum[4]];
```

```wl
TContextToTermTree[snap] === TTermExpr[TNum[3] + TNum[4]]
```

<!-- => True -->

After a reset the snapshot still gives the same tree:

```wl
TReset[];
```

```wl
snap = TContextSnapshot[TNum[3] + TNum[4]];
```

```wl
TReset[];
```

```wl
TContextToTermTree[snap]
```

<!-- => "OP2"["+", "NUM"[3], "NUM"[4]] -->

## Possible Issues

A snapshot taken without a root has no tree:

```wl
TContextToTermTree[TContextSnapshot[]]
```

<!-- => Missing["NoRoot"] -->
