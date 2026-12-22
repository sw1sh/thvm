---
Template: Symbol
Name: TContextDestroy
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TContextDestroy
Keywords: [context, destroy, free, slot, release]
SeeAlso: [TContext, TContextNew, TContextCurrent, TContextList, TInContext, TReset]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TContextDestroy]()[*ctx*]</code> frees the runtime state of the context *ctx* and gives its slot number.

## Details & Options

- *ctx* is a <code>[TContext]()[*n*]</code> handle made by <code>[TContextNew]()</code>.
- The slot becomes free, and the next <code>[TContextNew]()</code> allocates it again.
- Slot 0, the default context, is kept: <code>[TContextDestroy]()[[TContext]()[0]]</code> does nothing and gives 0. `TFree[]` tears the default context down.
- The slot number is given whether or not a context was allocated there, so destroying the same handle twice gives the same slot twice.

## Basic Examples

Allocate a context and free it:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->

The context is gone from the list of contexts:

```wl
TContextList[]
```

<!-- => {TContext[0]} -->

## Scope

Free several contexts at once:

```wl
ctxs = Table[TContextNew[], 3]
```

<!-- => a list of three TContext summary boxes, for slots 1, 2 and 3, when no other context is allocated -->

```wl
TContextDestroy /@ ctxs
```

<!-- => {1, 2, 3} -->

## Possible Issues

The default context is not destroyed:

```wl
TContextDestroy[TContext[0]]
```

<!-- => 0 -->

```wl
TContextList[]
```

<!-- => {TContext[0]} -->
