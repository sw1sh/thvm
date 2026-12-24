# netmodel-mnist

Training real Wolfram / tinygrad architectures from scratch on MNIST through
the THVMLink tensor surface, and comparing accuracy.

```
wolframscript -file lenet_train.wls                              # NetModel["LeNet"], as-is (eager loop)
DEV=metal wolframscript -file ../../wl/THVMLink/Examples/lenet_metal_tutorial.wls   # inert-loop NetTrain on the GPU
DEV=METAL python3 lenet_tinygrad.py                              # tinygrad, same LeNet arch, same backend
wolframscript -file beautiful_mnist_train.wls                    # tinygrad beautiful_mnist arch
```

| Architecture | thvm-trained (from scratch) | reference |
|---|---|---|
| **LeNet** (`NetModel["LeNet"]`, lifted as-is) | ~87.9% (256 imgs, full-batch, 60 rounds; Metal GPU via inert-loop `NetTrain`) | tinygrad same arch/backend: ~0.77 (256 imgs, 60 rounds); pretrained `"LeNet Trained on MNIST Data"`: 99.0% (60k) |
| **beautiful_mnist** (exact arch, BatchNorm) | ~95.1% (1024 imgs, mini-batch BS=64, 8 epochs) | tinygrad full-data run: ~99.5% |

Both architectures train end to end on the tensor surface. The from-scratch
runs trail the full-60k references because they see small subsets; the deeper
BatchNorm net (beautiful_mnist) beats the shallower LeNet, as expected.

## Two TFromNet capabilities this exercised

- **LeNet**. `NetModel["LeNet"]` returns the uninitialised architecture.
  On older Wolfram Language versions the weights can be `Automatic`.
  `NetInitialize` supplies random weights so `TFromNet` can lift it
  directly. The host handles image input with `ImageData` and class
  output with argmax and `NetDecoder`.
- **BatchNorm**. `fromLayer[BatchNormalizationLayer]` maps to
  `TBatchNormTrain`, which uses batch statistics and learns scaling
  and biases. All 14 parameters of beautiful_mnist remain trainable.

## Metal

The [LeNet tutorial](../../wl/THVMLink/Examples/lenet_metal_tutorial.wls)
builds a fixed set of 294 kernels once and reuses it with `TWnf` each
round. Check `TKernelCount[]` on the active device after building the
`"TrainingNet"` term. In this run the count stayed at 294, and the step
took about 79 ms on an Apple M3 Max, compared with about 32 ms for
tinygrad on the same network and backend.

The **beautiful_mnist** backward still over-fuses into 1300+ kernels and can
leave the Metal GPU unresponsive on both thvm and tinygrad. Recovery
can require a reboot. Always prescreen `TKernelCount[]` and keep it well under a few
hundred before any `DEV=metal` training step. (The small conv8 head in
`../mnist-step` is ~40 kernels and is also Metal-safe.)
