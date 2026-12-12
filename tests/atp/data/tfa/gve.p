tff(c_type, type, c: $int).
tff(f_type, type, f: $int > $int).
tff(power_type, type, power: ($int * $int) > $int).
tff(schema, axiom, ! [X:$int] :
  ($less(X,0) | c = $product(2,power(2,X)) | f(c) != $sum(X,1))).
tff(bound, axiom, ~ $less($sum(f(c),$uminus(1)),0)).
tff(goal, conjecture, $product(2,power(2,$sum(f(c),$uminus(1)))) = c).
