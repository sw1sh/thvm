#!/bin/bash
# Five FOF problems of TPTP that the in-process portfolio (bin/tptp_inproc)
# proved fast before the clausal lanes dropped truth-constant literals and
# stopped superposing from variables where Vampire does not.
#
# The clausal lanes drop a clause's false literals ($false, ~$true) and
# leave out a clause with a true one (fof_clausal_prepass_once), so a lane
# must take the same given-clause steps on a problem as on its text with
# the truth constants simplified away: LCL638+1.005 with each "| $false )"
# turned into ")" (vamp-lpo-av), SEU420+3 with its "$true" axioms deleted
# from it and its includes (vamp-sx-s10).  Reading $true and $false as
# atoms instead took 2652 and 609 steps on the originals, 8738 and 3131 on
# the simplified texts, and made LCL638+1.005, SEU420+3 and SEU420+4 fast.
# ITP011+2 likewise: vamp-sx-lpo, the one lane that proves it within 3 s,
# took 689 steps reading the constants as atoms and takes 1212 now.  Its
# constants sit inside equivalences of the conjecture, which the clausifier
# names, so the simplified text (no names, 2944 steps) is no step check
# there; its axiom clauses after the pre-pass are the simplified text's.
# Each of the five must still be proved by the lane that proves it fastest
# alone, and the portfolio must prove GEO528+1 within --wall=15: vamp-pre
# needs 3524 steps, about all of its FOF_SUP_VAMP slice, and epr-dis-sac
# (682 steps) proves it when that slice falls short.
#
# Usage: tests/atp/atp_inproc_fol_losses.sh TPTP_ROOT [bin/tptp_inproc]
#   Build the binary with
#   make bin/tptp_inproc WL_INCLUDE=<directory holding WolframLibrary.h>.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
TPTP_ROOT=${1:?usage: $0 TPTP_ROOT [bin/tptp_inproc]}
BIN=${2:-$ROOT/bin/tptp_inproc}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

# run ROOT PROBLEM WALL [LANE]: status, winning lane and its steps.
run() {
  local out
  out=$(TPTP=$1 THVM_TPTP_TRACE=1 THVM_TPTP_LANE=${4:-} "$BIN" --wall="$3" "$1/$2" 2>&1)
  printf '%s %s %s\n' \
    "$(printf '%s\n' "$out" | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -1)" \
    "$(printf '%s\n' "$out" | sed -n 's/^tptp lane \([^ ]*\) .* r=[1-9].*/\1/p' | head -1)" \
    "$(printf '%s\n' "$out" | sed -n 's/^tptp lane .* steps \([0-9]*\) r=[1-9].*/\1/p' | head -1)"
}

# The simplified copies: a problem and its includes under $TMP/simple.
python3 - "$TPTP_ROOT" "$TMP/simple" <<'EOF'
import os, re, sys
root, out = sys.argv[1], sys.argv[2]
TRUE_AXIOM = re.compile(r"fof\(\s*[^,]+,\s*\w+,\s*\$true\s*\)\.\s*", re.S)
def copy(rel, edit):
    text = open(os.path.join(root, rel)).read()
    os.makedirs(os.path.dirname(os.path.join(out, rel)), exist_ok=True)
    open(os.path.join(out, rel), "w").write(edit(text))
    return text
copy("Problems/LCL/LCL638+1.005.p", lambda t: re.sub(r"\|\s*\$false\s*\)", ")", t))
seu = copy("Problems/SEU/SEU420+3.p", lambda t: TRUE_AXIOM.sub("", t))
for inc in re.findall(r"^include\('([^']+)'\)", seu, re.M):
    copy(inc, lambda t: TRUE_AXIOM.sub("", t))
EOF

for x in LCL/LCL638+1.005:vamp-lpo-av SEU/SEU420+3:vamp-sx-s10; do
  p=Problems/${x%%:*}.p
  lane=${x##*:}
  read -r _ _ a <<< "$(run "$TPTP_ROOT" "$p" 20 "$lane")"
  read -r _ _ b <<< "$(run "$TMP/simple" "$p" 20 "$lane")"
  if [ -z "$a" ] || [ "$a" != "$b" ]; then
    echo "  FAIL: $lane on $(basename "$p" .p) takes ${a:-no proof} steps, ${b:-no proof} on the simplified text"
    fail=1
  else
    echo "  ok: $lane on $(basename "$p" .p) takes $a steps, as on the simplified text"
  fi
done

# PROBLEM:LANE runs LANE alone for 20 s; an empty LANE runs the portfolio for 15 s.
for x in LCL/LCL638+1.005:vamp-pre0 SEU/SEU420+3:vamp-pre SEU/SEU420+4:vamp-sx-s10 \
         ITP/ITP011+2:vamp-sx-lpo GEO/GEO528+1:epr-dis-sac GEO/GEO528+1:; do
  p=Problems/${x%%:*}.p
  lane=${x##*:}
  wall=15
  if [ -n "$lane" ]; then
    wall=20
  fi
  read -r status winner steps <<< "$(run "$TPTP_ROOT" "$p" "$wall" "$lane")"
  what=${lane:-the portfolio}
  if [ "$status" != "Theorem" ]; then
    echo "  FAIL: $what gives ${status:-no status} on $(basename "$p" .p)"
    fail=1
  else
    echo "  ok: $what proves $(basename "$p" .p) (lane ${winner:-?}, $steps steps)"
  fi
done

if [ $fail -ne 0 ]; then
  exit 1
fi
echo "atp_inproc_fol_losses: ok"
