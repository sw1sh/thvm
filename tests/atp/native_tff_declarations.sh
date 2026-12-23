#!/usr/bin/env bash
# The declarations of a typed proof that FindProof prints by default, and what
# strict replay makes of the problem's own: a quoted sort that starts with a
# dollar sign, a library included twice, a symbol of a Boolean argument.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
prover=${1:-$root/bin/FindProof}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export TPTP=$d THVM_PROOFCHECK_ATP=0
cd "$d"

prove() { "$prover" --szs --proof --wall=5 input >"$1"; grep -q '^% SZS status Theorem' "$1" || { echo "$1: not proved"; exit 1; }; }
# check PROOF VERDICT
check() {
  local got
  got=$(THVM_PROOFCHECK_STRICT=1 "$prover" --check --szs "$1" 2>/dev/null | sed -n 's/^% SZS status \([A-Za-z]*\) .*/\1/p')
  [[ $got == "$2" ]] || { echo "$1: $got, expected $2"; exit 1; }
}

cat >input <<'END'
tff(world,type,'$ki_world': $tType).
tff(other,type,other: $tType).
tff(here,type,'$here': '$ki_world').
tff(sees,type,sees: ('$ki_world' * '$ki_world') > $o).
tff(q,type,q: other > $o).
tff(unused,axiom,! [X: other] : q(X)).
tff(blind,type,blind: '$ki_world' > $o).
tff(self,axiom,! [W: '$ki_world'] : (sees(W,W) | blind(W))).
tff(eyes,axiom,! [W: '$ki_world'] : ~ blind(W)).
tff(goal,conjecture,sees('$here','$here')).
END
prove world
grep -q "^tff(proof_sort_[0-9]*,type,'\$ki_world':\$tType)" world || { echo "the sort is not declared"; exit 1; }
! grep -q '[^'"'"']\$ki_world' world || { echo "the sort lost its quotes"; exit 1; }
! grep -q '^tff(proof_sort_[0-9]*,type,other:' world || { echo "a sort the proof does not use"; exit 1; }
check world VerifiedGood
# Without quotes the name would be a type of TPTP, which has none of that name.
sed "s/'\\\$ki_world'/\$ki_world/g" world >bare
check bare Unknown
"$prover" --szs --proof --typed-proof=0 --wall=5 input >erased
! grep -q '^tff(' erased || { echo "--typed-proof=0 prints a typed proof"; exit 1; }

cat >lib.ax <<'END'
tff(s,type,s: $tType).
tff(p,type,p: s > $o).
tff(c,type,c: s).
END
cp lib.ax twice.ax
cat >input <<'END'
include('lib.ax').
include('twice.ax').
tff(r,type,r: s > $o).
tff(all,axiom,! [X: s] : (p(X) | r(X))).
tff(none,axiom,! [X: s] : ~ r(X)).
tff(goal,conjecture,p(c)).
END
prove twice
check twice VerifiedGood
# The second file gives p another type.
sed 's/p: s > \$o/p: ( s * s ) > $o/' lib.ax >twice.ax
check twice Unknown

cat >input <<'END'
tff(s,type,s: $tType).
tff(h,type,h: $o > s).
tff(p,type,p: s > $o).
tff(c,type,c: s).
tff(all,axiom,! [X: s] : p(X)).
tff(both,axiom,! [B: $o] : p(h(B))).
tff(goal,conjecture,p(c)).
END
cat >good <<'END'
tff(f0,axiom,(! [X: s] : p(X)),file('input',all)).
tff(f1,conjecture,p(c),file('input',goal)).
tff(f2,negated_conjecture,~ p(c),inference(negated_conjecture,[status(cth)],[f1])).
tff(c0,plain,(! [X: s] : p(X)),inference(cnf_transformation,[status(thm)],[f0])).
tff(c1,plain,~ p(c),inference(cnf_transformation,[status(thm)],[f2])).
tff(c2,plain,$false,inference(resolution,[status(thm)],[c0,c1])).
END
check good VerifiedGood
# An axiom that the problem does not state.
sed 's/^tff(f0,axiom,(! \[X: s\] : p(X))/tff(f0,axiom,(! [X: s] : ~ p(X))/' good >wrong
check wrong Unknown
# A cited formula that applies h is refused, though it is the original's.
sed 's/p(c)/p(h($true))/g' good >boolean
sed 's/p(c)/p(h($true))/g' input >other
mv other input
check boolean Unknown
# A formula with a type error makes the problem unreadable, cited or not.
cat >input <<'END'
tff(s,type,s: $tType).
tff(p,type,p: s > $o).
tff(c,type,c: s).
tff(all,axiom,! [X: s] : p(X)).
tff(typo,axiom,! [X: s] : q(X)).
tff(goal,conjecture,p(c)).
END
check good Unknown
sed -i.bak 's/q(X)/p(X)/' input
check good VerifiedGood
echo "tff declarations: ok"
