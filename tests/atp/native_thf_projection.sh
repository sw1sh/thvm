#!/usr/bin/env bash
# Authenticate a first-order subproblem of a typed higher-order input.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8

cat > "$d/base" <<'END'
thf(p_type,type,p:$i>$o).
thf(f_type,type,f:$i>$i).
thf(id_type,type,id:$i>$i).
thf(all_type,type,all:($i>$o)>$o).
thf(all_def,definition,all = (^ [P:$i>$o] : ! [X:$i] : (P @ X))).
thf(id_def,definition,id = (^ [Y:$i] : (f @ (f @ Y)))).
thf(px,axiom,all @ (^ [V:$i] : (p @ (id @ V)))).
END
cat > "$d/goal" <<'END'
thf(goal,conjecture,all @ (^ [Z:$i] : (p @ (f @ (f @ Z))))).
END
cat > "$d/source" <<'END'
include('lib.ax').
END
cat "$d/source" "$d/goal" > "$d/input"
cat > "$d/good" <<'END'
fof(a,axiom,! [A] : p(id(A)),file('input',px),[definition_unfolding([all_def])]).
fof(b,definition,! [B] : id(B)=f(f(B)),file('input',id_def)).
fof(c,conjecture,! [C] : p(f(f(C))),file('input',goal),[definition_unfolding([all_def])]).
fof(n,negated_conjecture,~(! [C] : p(f(f(C)))),inference(negated_conjecture,[status(cth)],[c])).
fof(e,plain,? [C] : ~p(f(f(C))),inference(nnf_transformation,[status(thm)],[n])).
fof(s,plain,~p(f(f(sk))),inference(skolemisation,[status(esa),new_symbols(skolem,[sk])],[e])).
cnf(p1,plain,p(id(A)),inference(cnf_transformation,[status(esa)],[a])).
cnf(p2,plain,id(B)=f(f(B)),inference(cnf_transformation,[status(esa)],[b])).
cnf(p3,plain,~p(f(f(sk))),inference(cnf_transformation,[status(esa)],[s])).
cnf(p4,plain,p(f(f(A))),inference(demodulation,[status(thm)],[p2,p1])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[p3,p4])).
END

check() {
  local name=$1 want=$2 mode
  for mode in 1 native; do
    THVM_PROOFCHECK_STRICT=$mode timeout 13 "$checker" --check --szs "$d/$name" >"$d/check" 2>&1
    if [[ $want == yes ]]; then
      grep -q '^% SZS status VerifiedGood ' "$d/check" || { tail -16 "$d/check"; exit 1; }
      grep -q 'THF first-order projection authenticated' "$d/check"
    else
      if grep -q '^% SZS status VerifiedGood ' "$d/check"; then
        echo "accepted $name"
        exit 1
      fi
      grep -Eq '^% SZS status (VerifiedBad|Unknown) ' "$d/check"
    fi
  done
}
cp "$d/base" "$d/lib.ax"
check good yes

# A retained function definition can suffice on its own. No expansion
# may be claimed when the source uses only first-order quantifiers.
cat > "$d/input" <<'END'
thf(p_type,type,p:$i>$o).
thf(f_type,type,f:$i>$i).
thf(id_type,type,id:$i>$i).
thf(id_def,definition,id = (^ [Y:$i] : (f @ (f @ Y)))).
thf(px,axiom,! [V:$i] : (p @ (id @ V))).
thf(goal,conjecture,! [Z:$i] : (p @ (f @ (f @ Z)))).
END
sed 's/,\[definition_unfolding.*$/)./' "$d/good" > "$d/plain"
check plain yes
check good no
cp "$d/input" "$d/individuals"
{ echo 'thf(s_type,type,s:$tType).'; sed 's/\$i/s/g' "$d/individuals"; } > "$d/input"
check plain no
cat "$d/source" "$d/goal" > "$d/input"
check plain no
awk 'BEGIN{for(i=0;i<110;++i) printf "thf(t%d,type,s%d:$i).\n",i,i;
  for(i=0;i<290;++i) print "% Padding the included original to exceed the smaller typed profile."}' >> "$d/lib.ax"
check good yes
# Only the conjecture is used. Uncited definitions need no proof records.
cat "$d/lib.ax" - > "$d/input" <<'END'
thf(a_type,type,a:$i).
thf(id_goal,conjecture,((p @ a) => (p @ a))).
END
cat > "$d/alone" <<'END'
fof(c,conjecture,(p(a) => p(a)),file('input',id_goal)).
fof(n,negated_conjecture,~(p(a) => p(a)),inference(negated_conjecture,[status(cth)],[c])).
fof(e,plain,(p(a) & ~p(a)),inference(nnf_transformation,[status(thm)],[n])).
cnf(p1,plain,p(a),inference(cnf_transformation,[status(esa)],[e])).
cnf(p2,plain,~p(a),inference(cnf_transformation,[status(esa)],[e])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[p1,p2])).
END
check alone yes
sed 's/(p @ a) => (p @ a)/(p @ a) => (p @ (f @ a))/' "$d/input" > "$d/altered"
cp "$d/altered" "$d/input"
check alone no
cat "$d/lib.ax" "$d/goal" > "$d/input"
check good yes
cat "$d/source" "$d/goal" > "$d/input"
sed '1s/all_def/id_def/' "$d/good" > "$d/citation"
sed '3s/all_def/all_def,all_def/' "$d/good" > "$d/repeated"
sed '1s/,\[definition_unfolding.*$/)./' "$d/good" > "$d/missing"
sed '2s/definition/axiom/' "$d/good" > "$d/role"
sed '2s/id(B)=f(f(B))/f(f(B))=id(B)/' "$d/good" > "$d/swapped"
sed '2s/f(B)/f(f(B))/' "$d/good" > "$d/changed"
sed '3s/goal/px/' "$d/good" > "$d/target"
sed '1s/id(A)/id(X)/' "$d/good" > "$d/open"
sed 's/~p(f(f(sk)))/~p(id(sk))/' "$d/good" > "$d/witness"
sed 's/\[p3,p4\]/[p3,p3]/' "$d/good" > "$d/closing"
for bad in citation repeated missing role swapped changed target open witness closing; do check "$bad" no; done
sed 's/f:\$i>\$i/f:$i>$o/' "$d/base" > "$d/lib.ax"
check good no
sed 's/(f @ Y)/(f @ (f @ Y))/' "$d/base" > "$d/lib.ax"
check good no
sed 's/! \[X:/? [X:/' "$d/base" > "$d/lib.ax"
check good no
cat "$d/base" "$d/base" > "$d/lib.ax"
check good no
cp "$d/base" "$d/lib.ax"
sed "s/lib.ax')/lib.ax',[px])/" "$d/source" > "$d/input"
cat "$d/goal" >> "$d/input"
check good no
echo 'typed first-order projection replay passed'
