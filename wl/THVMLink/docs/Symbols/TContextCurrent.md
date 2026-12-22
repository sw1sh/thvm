---
Template: Symbol
Name: TContextCurrent
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TContextCurrent
Keywords: [context, current context, slot, active context]
SeeAlso: [TContext, TContextNew, TContextList, TInContext, TContextDestroy]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TContextCurrent]()[]</code> gives the handle of the context the runtime is currently using.

## Details & Options

- The result is a <code>[TContext]()[*n*]</code> handle. It is <code>[TContext]()[0]</code>, the default context, unless an evaluation inside <code>[TInContext]()</code> has switched to another one.
- <code>[TInContext]()[*ctx*, *expr*]</code> makes *ctx* current while it evaluates *expr* and restores the previous context afterwards, also when *expr* throws.
- Allocating a context with <code>[TContextNew]()</code> does not make it current.

## Basic Examples

The current context at the start of a session:

```wl
TContextCurrent[]
```

<!-- => TContext[0] -->

## Scope

Inside <code>[TInContext]()</code> the current context is the one given:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
TInContext[ctx, TContextCurrent[]]
```

<!-- => TContext[1] -->

Afterwards the default context is current again:

```wl
TContextCurrent[]
```

<!-- => TContext[0] -->

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->
