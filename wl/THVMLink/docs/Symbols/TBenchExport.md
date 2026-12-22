---
Template: Symbol
Name: TBenchExport
Context: WolframInstitute`THVMLink`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TBenchExport
Keywords: [benchmark, export, file, text, snapshot, diff]
SeeAlso: [TBench, TBenchReport, Export]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TBenchExport]()[*result*, *file*]</code> writes the report of the <code>[TBench]()</code> result *result* to the text file *file* and gives the file name.

## Details & Options

- The file holds the lines of <code>[TBenchReport]()[*result*]</code> as plain text, so that a later run can be compared with an earlier one by diffing the two files.
- An existing *file* is overwritten.
- The result is the name of the file written.

## Basic Examples

Benchmark three steps that each add 1 to a vector:

```wl
b = TBench[<|"Name" -> "add", "InitFn" -> Function[TTensorCreate[{1., 2.}]], "StepFn" -> Function[{h, t}, TRealize[h + 1.]; h], "NumSteps" -> 3|>];
```

Write its report to a file in the temporary directory:

```wl
file = TBenchExport[b, FileNameJoin[{$TemporaryDirectory, "thvm_bench.txt"}]]
```

<!-- => the path of thvm_bench.txt in the temporary directory -->

## Scope

Read the file back. The first line names the run:

```wl
b = TBench[<|"Name" -> "add", "InitFn" -> Function[TTensorCreate[{1., 2.}]], "StepFn" -> Function[{h, t}, TRealize[h + 1.]; h], "NumSteps" -> 3|>];
```

```wl
file = TBenchExport[b, FileNameJoin[{$TemporaryDirectory, "thvm_bench.txt"}]];
```

```wl
First[Import[file, "Lines"]]
```

<!-- => "TBench: add / CPU / 3 steps" -->

```wl
DeleteFile[file];
```
