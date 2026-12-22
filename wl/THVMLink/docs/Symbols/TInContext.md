---
Template: Symbol
Name: TInContext
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TInContext
Keywords: [context, evaluate in context, current context, scoping, heap]
SeeAlso: [TContext, TContextNew, TContextCurrent, TContextDestroy, TContextList, TReset]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TInContext]()[*ctx*, *expr*]</code> evaluates *expr* with the context *ctx* as the current runtime context.

## Details & Options

- <code>[TInContext]()</code> has attribute [HoldRest](): *expr* is evaluated only after *ctx* is current.
- Terms, tensors and kernels made while *expr* evaluates belong to *ctx*, not to the default context.
- The previous current context is restored afterwards, also when *expr* throws.
- *ctx* is a <code>[TContext]()[*n*]</code> handle made by <code>[TContextNew]()</code>, or <code>[TContext]()[0]</code> for the default context.
- The result is the value of *expr*.

## Basic Examples

Evaluate in a fresh context:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
TInContext[ctx, TContextCurrent[]]
```

<!-- => TContext[1] -->

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->

## Scope

A new context has its own empty heap:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
TInContext[ctx, THeapPos[]]
```

<!-- => 0 -->

A term made inside records the slot of its context:

```wl
TInContext[ctx, TNum[7]["ctx"]]
```

<!-- => 1 -->

A term made outside it records the default slot:

```wl
TNum[7]["ctx"]
```

<!-- => 0 -->

Free the context:

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->

---

Tensors work inside a context:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
TInContext[ctx, Normal[TRealize[TTensorCreate[{1., 2.}] + 1.]]]
```

<!-- => {2., 3.} -->

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->

## Possible Issues

The previous context is restored when *expr* throws:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
Catch[TInContext[ctx, Throw[5]]]
```

<!-- => 5 -->

```wl
TContextCurrent[]
```

<!-- => TContext[0] -->

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->
