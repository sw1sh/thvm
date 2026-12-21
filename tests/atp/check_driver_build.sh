#!/usr/bin/env bash
# The ATP drivers call LibraryLink entries but never compile a runtime module.
set -euo pipefail
cd "$(dirname "$0")/../.."
for platform in Darwin Linux; do
  plan=$(make -Bn UNAME_S="$platform" HAVE_METAL= HAVE_CUDA= \
    bin/atp_replay bin/tptp_inproc bin/test_atp_clausifier_reload)
  if grep -Eq 'thvm_runtime_blob|thvm_inline\.c|tools/build/[^ ]+\.py' <<< "$plan"; then
    echo "$platform ATP drivers depend on the embedded runtime source" >&2
    exit 1
  fi
  grep -Fq -- '-o bin/atp_replay wl/THVMLink/CSource/replay.c' <<< "$plan"
  grep -Fq -- '-o bin/tptp_inproc wl/THVMLink/CSource/tptp_inproc.c' <<< "$plan"
  grep -Fq -- '-o bin/test_atp_clausifier_reload tests/atp/test_atp_clausifier_reload.c' <<< "$plan"
done
echo 'ATP driver build plans passed for Darwin and Linux'
