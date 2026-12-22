#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_ATP_FOF_SAT=500 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:sorts=1,vq=1,s2a_formula=1,s2at=2,avatar=1,vavatar=1,acc=0,sac=1,anc=3,sup=1,awr=1:0,sims_off=1,updr_off=1,erd_off=1

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --wall=5 "${@:3}" "$stage/input" >"$stage/$1.out" 2>"$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep -E '^\[(TG|TP|TN)\]' "$stage/$1.trace" >"$stage/$1.search"
}
cat >"$stage/input" <<'INPUT'
tff(a_type,type,state_type:$tType).
tff(b_type,type,other:$tType).
tff(z_type,type,z:other).
tff(a_decl,type,a:state_type).
tff(b_decl,type,b:state_type).
tff(c_decl,type,c:state_type).
tff(p_decl,type,p:state_type>$o).
tff(q_decl,type,q:state_type>$o).
tff(r_decl,type,r:state_type>$o).
tff(closure,axiom, ![X:state_type]: (p(X) => (a=X | b=X | c=X))).
tff(pa,axiom,p(a)).
tff(pb,axiom,p(b)).
tff(pc,axiom,p(c)).
tff(ra,axiom,r(a)).
tff(rb,axiom,r(b)).
tff(rc,axiom,r(c)).
tff(u_decl,type,u:state_type>$o).
tff(imply,axiom, ![X:state_type]: (p(X) => (q(X) | u(X)))).
tff(block,axiom, ![X:state_type]: (p(X) => (q(X) | ~u(X)))).
tff(goal,conjecture, ![X:state_type]: (p(X) => q(X))).
tff(noise_decl,type,noise:other>$o).
tff(noise_ax,axiom,noise(z)).
INPUT
run ordinary ''
run off ,s2a_source=0
cmp "$stage/ordinary.search" "$stage/off.search"
run on ,s2a_source=1
grep -Eq '^\[TP\] final: .*a = tag_state_type\(X0\).*age:1}' "$stage/off.search"
grep -Eq '^\[TP\] final: .*a = tag_state_type\(X0\).*age:255}' "$stage/on.search"
grep -Fq 'tag_state_type(a) = a {goal:0,age:255}' "$stage/on.search"
grep -Fq 'tag_state_type(sk0) = sk0 {goal:1,age:0}' "$stage/on.search"
grep -Fq 'p(a) {goal:0,age:255}' "$stage/on.search"
grep -Fq 'p(a) {goal:0,age:1}' "$stage/off.search"
run output ,s2a_source=1 --proof
cmp "$stage/on.search" "$stage/output.search"
grep -Fq '[TG] active: 4. p(a)' "$stage/off.search"
grep -Fq '[TG] active: 4. u(X0)' "$stage/on.search"

# Check the actual typed witness, the six Boolean declarations and all
# seven citations in the closing conflict against the original problem.
export THVM_PROOFCHECK_DBG=1
cp "$stage/input" "$stage/original"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/output.out" > "$stage/target.proof"
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -7 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/target.proof" "$stage/$1.proof"; then
    exit 1
  fi
  check "$1" Unknown
}
check target VerifiedGood
grep -Fq 'lifted TFF verified: 32 formulas, 1 witness' "$stage/target.check"
grep -Fq 'AVATAR final conflict checked: 7 clauses over 6 names' "$stage/target.check"
reject undeclared '/^tff(proof_guard_0,/d'
reject extra '/^tff(proof_guard_0,/a\
tff(extra,type,unused:$o).'
reject collision '/^tff(proof_guard_0,/s/spl0:/p:/'
reject wrong_sort '/^tff(proof_guard_0,/s/\$o/state_type/'
reject witness_sort '/^tff(proof_witness_0,/s/state_type/other/'
reject binder '/^tff(f9_sk,/s/bind(X,/bind(Y,/'
reject witness '/^tff(f9_sk,/s/p(sk0)/p(a)/'
reject capture '/^tff(f9_sk,/s/p(sk0)/p(X)/'
reject parent '/^tff(f9_sk,/s/\[f9_neg\]/[f9]/'
reject body '/^tff(sdef0,/s/p(sk0)/q(sk0)/'
reject guard '/^tff(sdef0,/s/\[spl0\]/[spl2]/'
reject role '/^tff(sdef0,/s/definition,/plain,/'
reject attribution '/^tff(p17,/s/\[sdef0\]/[sdef1]/'
reject unknown '/^tff(p27,/s/inference(resolution/inference(mystery/'
reject missing '/^tff(sat_ref,/s/, sct0//'
reject changed '/^tff(sat_ref,/s/ssp6, /ssp8, /'
reject status '/^tff(sat_ref,/s/status(thm)/status(esa)/'
# Ordinary naming retains the sorted witness guard as a true component.
run lifted '' --proof
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/lifted.out" > "$stage/ordinary.proof"
check ordinary VerifiedGood
grep -Fq 'lifted TFF verified: 87 formulas' "$stage/ordinary.check"
grep -Fq 'AVATAR final conflict checked: 18 clauses over 17 names' "$stage/ordinary.check"
cp "$stage/ordinary.proof" "$stage/target.proof"
reject true_source '/^tff(c9,/s/\[f9_sk\]/[c10]/'
reject true_name '/^tff(sdef4,/s/\$true/\$false/'
reject true_component '/^tff(p23,/s/\[sdef4\]/[sdef0]/'
reject true_guard '/^tff(p60,/s/spl4/spl2/'
reject true_equation '/^tff(p60,/s/b = sk0/c = sk0/'
sed '/^tff(imply,/s/p(X)/r(X)/' "$stage/input" > "$stage/changed"
mv "$stage/changed" "$stage/input"
check target Unknown

# A ground goal needs guards, but no witness declarations.
sed '/^tff(goal,/s/!.*/q(a))./' "$stage/original" > "$stage/input"
run ground ,s2a_source=1 --proof
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/ground.out" > "$stage/target.proof"
check target VerifiedGood
grep -Fq 'lifted TFF verified: 35 formulas, 0 witnesses' "$stage/target.check"
reject ground_bind '/^tff(f9_sk,/s/status(esa)/status(esa), bind(X,a)/'
reject ground_skolem '/^tff(f9_sk,/s/q(a)/q(b)/'
reject ground_guard '/^tff(sdef6,/s/u(X0)/r(X0)/'

# With splitting disabled the same implication closes on two units.
sed -e '/^tff(block,/d' -e '/^tff(imply,/s/(q(X) | u(X))/q(X)/' "$stage/original" > "$stage/input"
cfg=cfg:sorts=1,vq=1,s2a_formula=1,s2at=1,avatar=0,sup=1,awr=1:0,sims_off=1,updr_off=1,erd_off=1
run units ,s2a_source=1 --proof
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/units.out" > "$stage/target.proof"
check target VerifiedGood
grep -Fq 'lifted TFF verified: 9 formulas, 1 witness' "$stage/target.check"
reject units_parent '/^tff(.*plain, \$false,/s/\[\([a-z0-9]*\), [a-z0-9]*\]/[\1, \1]/'
for bad in -1 2; do
  THVM_TPTP_LANE="$cfg,s2a_source=$bad" timeout 9 "$solver" --wall=5 "$stage/input" >"$stage/bad.out" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/bad.out"
done

# An input function with a tag-like name is ordinary. Equality alone
# connects the goal and the unrelated equation.
cat >"$stage/input" <<'INPUT'
fof(tag_state_type_1,axiom,tag_state_type(a)=a).
fof(other,axiom,g(b)=b).
fof(goal,conjecture,tag_state_type(a)=a).
INPUT
cfg=cfg:sorts=1,vq=1,s2a_formula=1,s2at=3,avatar=0,sup=1,awr=1:0,sims_off=1,updr_off=1,erd_off=1
run raw '' --proof
run user ,s2a_source=1 --proof
cmp "$stage/raw.search" "$stage/user.search"
grep -Fq 'g(b) = b {goal:0,age:1}' "$stage/user.search"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/user.out" >"$stage/user.proof"
timeout 14 "$checker" --check --szs "$stage/user.proof" >"$stage/check" 2>&1
grep -q '^% SZS status VerifiedGood ' "$stage/check"
