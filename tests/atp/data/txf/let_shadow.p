%------------------------------------------------------------------------------
% File     : let_shadow.p
% Domain   : Typed first-order with FOOL (TX0)
% Problem  : $let bindings shadow symbols and are simultaneous
% Status   : Theorem
% Comments : The shapes of SWW972_1 and SYN000_4: a tuple binding and a list
%            of bindings swap a and b; a binding of r reads the declared r; a
%            function binding reads a variable bound outside it, under a
%            binder of the same name.
%------------------------------------------------------------------------------
tff(a_type, type, a: $i).
tff(b_type, type, b: $i).
tff(p_type, type, p: ($i * $i) > $o).
tff(g_type, type, g: ($i * $i) > $i).
tff(r_type, type, r: $o).
tff(p_ab, axiom, p(a, b)).
tff(shadow, conjecture,
    ( $let([a: $i, b: $i], [a, b] := [b, a], p(b, a))
    & $let([a: $i, b: $i], [a := b, b := a], p(b, a))
    & $let(r: $o, r := $ite(p(a, b), $true, r), r)
    & ! [Y: $i] :
        ( Y = b
       => $let(f: $i > $i, f(X) := g(X, Y), ! [Y: $i] : f(Y) = g(Y, b)) ) )).
%------------------------------------------------------------------------------
