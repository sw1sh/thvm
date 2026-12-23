# Sourced by the gates of the erased proof profiles. A lane prints its proof
# typed. Only a proof that tff_proof_lift (tools/atp_cli/tff_proof.c) refuses,
# such as one with sort tags, still has the erased form that these read.
#
# erased FILE SAVED: the typed proof $stage/FILE replays step by step. Then
# the erased proof of the same search, saved in data/tfa, takes its place.
erased() {
  if grep -Eq '^(fof|cnf)\(' "$stage/$1"; then
    echo "$1 is not typed" >&2
    return 1
  fi
  THVM_PROOFCHECK_STEPS=1 timeout 14 "$checker" --check --szs "$stage/$1" > "$stage/typed.check" 2>&1
  if ! grep -Fxq "% SZS status VerifiedGood for $1" "$stage/typed.check"; then
    echo "$1 does not replay" >&2
    return 1
  fi
  cp "$root/tests/atp/data/tfa/$2" "$stage/$1"
}
