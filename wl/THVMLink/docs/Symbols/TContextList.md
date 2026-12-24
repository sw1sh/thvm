---
Template: Symbol
Name: TContextList
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TContextList
Keywords: [context, list contexts, allocated, slots]
SeeAlso: [TContext, TContextNew, TContextDestroy, TContextCurrent, TInContext]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TContextList]()[]</code> gives the list of all allocated runtime contexts, the default context first.

## Details & Options

- The result is a list of <code>[TContext]()[*n*]</code> handles in increasing order of slot, always beginning with <code>[TContext]()[0]</code>.
- <code>[TContextNew]()</code> adds a handle to the list and <code>[TContextDestroy]()</code> removes one.

## Basic Examples

A session with only the default context:

```wl
TContextList[]
```

<!-- => {TContext[0]} -->

## Scope

Allocate two contexts:

```wl
ctxs = Table[TContextNew[], 2]
```

<!-- => a list of two TContext summary boxes, for slots 1 and 2, when no other context is allocated -->

They appear after the default context:

```wl
TContextList[]
```

<!-- => {TContext[0], TContext[1], TContext[2]} -->

Free them:

```wl
TContextDestroy /@ ctxs
```

<!-- => {1, 2} -->

```wl
TContextList[]
```

<!-- => {TContext[0]} -->
