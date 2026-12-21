#!/usr/bin/env bash
# The equations and patterns determine the constructors. Check both the
# chosen instance and the proof that its two sides meet.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10

prove() {
  timeout 14 "$solver" --proof --wall=3 --ueq-lane=constructor "$tmp/input" > "$tmp/proof" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/proof"
  grep -q 'inference(rw,' "$tmp/proof"
  grep -q 'inference(instantiate,' "$tmp/proof"
  timeout 14 "$cli" --check --szs "$tmp/proof" > "$tmp/replay" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
}

reject() {
  timeout 14 "$solver" --proof --wall=1 --ueq-lane=constructor "$tmp/input" > "$tmp/out" 2> "$tmp/log" || :
  grep -Eq '^% SZS status (GaveUp|Timeout) ' "$tmp/out"
  ! grep -q 'SZS output start' "$tmp/out"
}

cat > "$tmp/rules" <<'END'
cnf(sum0,axiom,join(o,Y)=Y).
cnf(sum1,axiom,join(s(X),Y)=s(join(X,Y))).
cnf(times0,axiom,times(o,Y)=o).
cnf(times1,axiom,times(s(X),Y)=join(Y,times(X,Y))).
END
cp "$tmp/rules" "$tmp/input"
echo 'cnf(goal,negated_conjecture,times(s(s(s(o))),s(s(o)))!=s(s(s(s(s(s(o))))))).' >> "$tmp/input"
prove
timeout 15 "$cli" --schedule --cores=2 --proof --szs --wall=5 "$tmp/input" > "$tmp/cli" 2> "$tmp/log"
grep -q 'schedule winner: constructor' "$tmp/log"
timeout 14 "$cli" --check --szs "$tmp/cli" > "$tmp/replay"
grep -q 'VerifiedGood' "$tmp/replay"

# Reuse one assignment across both occurrences. Keep the extra disequality
# out of the refutation.
cp "$tmp/rules" "$tmp/input"
echo 'cnf(other,axiom,s(o)!=o).' >> "$tmp/input"
echo 'cnf(goal,negated_conjecture,join(X,X)!=s(s(s(s(s(s(o))))))).' >> "$tmp/input"
prove
cp "$tmp/rules" "$tmp/input"
echo 'cnf(goal,negated_conjecture,join(X,X)!=s(s(s(s(s(o)))))).' >> "$tmp/input"
reject

cat > "$tmp/input" <<'END'
cnf(a,axiom,pick(empty)=off).
cnf(b,axiom,pick(push(X,S))=same(X,first(S))).
cnf(c,axiom,first(empty)=off).
cnf(d,axiom,first(push(X,S))=X).
cnf(e,axiom,same(X,X)=on).
cnf(f,axiom,same(on,off)=off).
cnf(g,axiom,same(off,on)=off).
cnf(goal,negated_conjecture,pick(X)!=on).
END
prove
sed 's/same(X,X)=on/same(X,X)=off/' "$tmp/input" > "$tmp/bad"
mv "$tmp/bad" "$tmp/input"
reject
cat > "$tmp/input" <<'END'
cnf(loop,axiom,next(s(X))=back(s(X))).
cnf(back,axiom,back(s(X))=next(s(X))).
cnf(base,axiom,next(o)=o).
cnf(goal,negated_conjecture,next(s(o))!=o).
END
reject
echo 'Constructor evaluation, shared variables, strict replay and refusals passed'
