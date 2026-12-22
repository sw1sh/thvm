---
Template: Symbol
Name: TBenchReport
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TBenchReport
Keywords: [benchmark, report, formatted, column, timing]
SeeAlso: [TBench, TBenchExport, TMemoryPlanReport, Column]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TBenchReport]()[*result*]</code> formats the [Association]() *result* of <code>[TBench]()</code> as a [Column]() of labeled lines.

## Details & Options

- The first line gives the name, the backend and the number of steps. Each further line gives one measurement: `wall_time_ms`, `ms_per_step`, `kernel_count`, `ten_count`, `total_live_kib`, `peak_concurrent_kib` and `slot_reuse_headroom_pct`.
- The report is a [Column]() of [Row]() lines, for display in a notebook or for printing.
- <code>[TBenchExport]()[*result*, *file*]</code> writes the same report to a text file.
- Any [Association]() is accepted, with absent keys formatted as [Missing](); input that is not an [Association]() returns unevaluated.

## Basic Examples

Benchmark three steps that each add 1 to a vector:

```wl
b = TBench[<|"Name" -> "add", "InitFn" -> Function[TTensorCreate[{1., 2.}]], "StepFn" -> Function[{h, t}, TRealize[h + 1.]; h], "NumSteps" -> 3|>];
```

Its report:

```wl
TBenchReport[b]
```

<!-- => a Column of eight lines: "TBench: add / CPU / 3 steps" followed by the seven measurements, the times depending on the machine -->

## Scope

The lines of the report, as a list:

```wl
b = TBench[<|"Name" -> "add", "InitFn" -> Function[TTensorCreate[{1., 2.}]], "StepFn" -> Function[{h, t}, TRealize[h + 1.]; h], "NumSteps" -> 3|>];
```

```wl
Length[First[TBenchReport[b]]]
```

<!-- => 8 -->
