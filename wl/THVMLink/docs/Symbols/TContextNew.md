---
Template: Symbol
Name: TContextNew
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TContextNew
Keywords: [context, new context, allocate, slot, device, separate heap]
SeeAlso: [TContext, TContextDestroy, TContextCurrent, TContextList, TInContext, TReset]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TContextNew]()[]</code> allocates a new runtime context and gives its [TContext]() handle.

<code>[TContextNew]()[*device*]</code> makes the device named *device* the default device of the new context.

## Details & Options

- The handle is <code>[TContext]()[*n*]</code> for the lowest free slot *n* from 1 to 15. Slot 0 is the default context, so at most 16 contexts exist at once.
- Each context has its own heap, tensors and compiled kernels. <code>[TInContext]()[*ctx*, *expr*]</code> evaluates *expr* inside a context.
- *device* is `"cpu"`, `"metal"` or `"cuda"`. Without it the new context uses the default device.
- <code>[TContextNew]()</code> does not make the new context current.
- A slot freed with <code>[TContextDestroy]()</code> is reused by the next allocation.
- When all 16 slots are in use, the result is a [Failure]() with the tag `"TContextOverflow"`.

## Basic Examples

Allocate a context:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

Its slot:

```wl
First[ctx]
```

<!-- => 1 -->

Free it again:

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->

## Scope

Allocate a context on the central processing unit (CPU):

```wl
cpu = TContextNew["cpu"]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

Its heap is empty, whatever the default context holds:

```wl
TInContext[cpu, THeapPos[]]
```

<!-- => 0 -->

Free it:

```wl
TContextDestroy[cpu]
```

<!-- => 1 -->

---

Allocation does not change the current context:

```wl
ctx = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
TContextCurrent[]
```

<!-- => TContext[0] -->

```wl
TContextDestroy[ctx]
```

<!-- => 1 -->

## Possible Issues

A freed slot is reused, so a handle kept after <code>[TContextDestroy]()</code> names the next context allocated in that slot:

```wl
old = TContextNew[]
```

<!-- => a TContext summary box for slot 1, when no other context is allocated -->

```wl
TContextDestroy[old]
```

<!-- => 1 -->

```wl
new = TContextNew[]
```

<!-- => a TContext summary box for slot 1 again -->

```wl
new === old
```

<!-- => True -->

```wl
TContextDestroy[new]
```

<!-- => 1 -->

---

At most 16 contexts exist, the default one included. Fill the remaining 15 slots:

```wl
ctxs = Table[TContextNew[], 15];
```

The next allocation fails:

```wl
TContextNew[]
```

<!-- => Failure["TContextOverflow", <|"Message" -> "TContextNew: context table full (CONTEXTS_CAP=16)"|>] -->

Free the 15 contexts:

```wl
TContextDestroy /@ ctxs;
```
