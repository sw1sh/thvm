#!/usr/bin/env bash
# The second argument contains the retained PUZ031_1 and PUZ135_1 pairs.
set -euo pipefail

checker=$1
pairs=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=12

check() {
  timeout 16 "$checker" --check --szs "$stage/proof.p" > "$stage/$1.log" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.log" || { tail -10 "$stage/$1.log"; exit 1; }
}
pair() {
  base="$pairs/$1"
  cp "$base/input" "$stage/input"
  cp "$base/proof.p" "$stage/proof.p"
  check "$1" VerifiedGood
  grep -Eq 'PCDBG (lifted TFF|sorted TF0) verified:' "$stage/$1.log"
}
reject() {
  sed -e "$3" "$base/$2" > "$stage/$2"
  if cmp -s "$stage/$2" "$base/$2"; then
    echo "$1 control did not change $2"
    exit 1
  fi
  check "$1" 'Unknown|VerifiedBad'
  cp "$base/$2" "$stage/$2"
}

pair PUZ031_1
reject argument proof.p 's/bind(Y,sk1(X))/bind(Y,sk1(Y))/'
reject quoted proof.p "s/bind(Y,sk1(X))/bind(Y,sk1('X'))/"
reject parameter proof.p 's/sk1:snail>plant/sk1:bird>plant/'
reject result proof.p 's/sk1:snail>plant/sk1:snail>bird/'
reject constant proof.p 's/sk1:snail>plant/sk1:plant/'
reject inserted proof.p 's/sk1:snail>plant/sk1:(snail * snail)>plant/'
reject symbol proof.p 's/new_symbols(skolem, \[sk1\])/new_symbols(skolem, [sk2])/'
reject witness proof.p '/^tff(f10_sk,/s/sk1(X)/sk2(X)/'
reject capture proof.p 's/bind(Y,sk1(X))/bind(X,sk1(X))/'
reject bind proof.p 's/, bind(Y,sk1(X))//'
reject sort input 's/! \[X: snail\] :/! [X: bird] :/'
reject source input '/^tff(pel47_14a,/,/^$/s/] : eats(/] : ~ eats(/'
pair PUZ135_1
reject guard proof.p 's/spl18:\$o/spl18:entry/'
reject component proof.p '/^tff(p288,/s/spl18/spl1/'
reject deletion proof.p '/^tff(c36,/s/entry_of(a)/entry_of(b)/'
reject parent proof.p '/^tff(c36,/s/\[c36_pre\]/[c27_pre]/'
reject kind proof.p '/^tff(c36,/s/equality_resolution_with_deletion/unsupported_rule/'
reject direction proof.p '/^tff(p345,/s/sculpture = entry/sculpture != entry/'
reject projection proof.p '/^tff(p345,/s/p344, sdef0/p344, sdef1/'
reject dependency proof.p '/^tff(p345,/s/p344, sdef0/p285, sdef0/'
reject projected_false proof.p '/^tff(f38,/s/\$true/$false/'
reject projected_sort proof.p '/^tff(f38,/s/knowheyan/unregistered/'
reject projected_branch proof.p '/^tff(p109,/s/entry_of(X0)/entry_of(a)/'
reject dedup proof.p '/^tff(p255,/s/second !=/second =/'
reject variable_position proof.p '/^tff(p2039,/s/a = X0/a = X1/'
reject conflict proof.p '/^tff(p290,/s/p288, p40/p288, p288/'
reject split proof.p '/^tff(sdef18,/s/entry_of(b)/entry_of(a)/'
reject missing proof.p '/^tff(sct0,/d'
reject disjunctive_demod proof.p '/^tff(p282,/s/superposition/demodulation/'
reject projected_demod proof.p '/^tff(p109,/s/superposition/demodulation/'
reject ground_deletion proof.p '/^tff(p283,/s/equality_resolution/equality_resolution_with_deletion/'
reject projected_binder proof.p '/^tff(c47,/s/knowheyan/entry/'
reject projected_witness proof.p '/^tff(f38,/s/knowheyan/entry/; /^tff(c47,/s/knowheyan/entry/'
reject projected_arity proof.p '/^tff(p81,/s/c22, c39/c22, c47/'
reject status_word proof.p "/^tff(p285,/s/status(thm)/status('thm')/"
reject additional_info proof.p '/^tff(p285,/s/))\.$/),[])./'
# Paramodulation at place_of(X0) could instantiate X0 to a. A demodulator
# matches the ground site and must leave the target variables untouched.
awk '{ print } /^tff\(p480,/ {
  print "tff(bad, plain, (a = a | (second != place_of(a) | ~ (spl34))), inference(demodulation, [status(thm)], [p314, p81]))."
}' "$base/proof.p" > "$stage/proof.p"
grep -q '^tff(bad,' "$stage/proof.p"
check target_instantiation 'Unknown|VerifiedBad'
sed '/^tff(bad,/s/demodulation/superposition/' "$stage/proof.p" > "$stage/good"
mv "$stage/good" "$stage/proof.p"
check valid_superposition VerifiedGood
cp "$base/proof.p" "$stage/proof.p"
reject original input '/^tff(laser_etching_info,/,/^$/s/entry_of(b)/entry_of(c)/'
echo 'strict typed projection, unary witnesses and guarded equality deletion ok'
