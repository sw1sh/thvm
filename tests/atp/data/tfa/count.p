%------------------------------------------------------------------------------
% File     : count.p
% Domain   : Typed first-order with arithmetic (TFA)
% Problem  : Counting a two-element collection
% English  : The empty collection counts 0, adding an element adds 1, so
%            a collection built from two additions counts 2.
% Status   : Theorem
% Comments : A user sort beside $int; needs the numeral fact 1 + 1 = 2.
%------------------------------------------------------------------------------
tff(collection_type, type, collection: $tType).
tff(element_type, type, element: $tType).
tff(empty_decl, type, empty: collection).
tff(add_decl, type, add: (element * collection) > collection).
tff(count_decl, type, count: collection > $int).
tff(a_decl, type, a: element).
tff(b_decl, type, b: element).
tff(count_empty, axiom, count(empty) = 0 ).
tff(count_add, axiom,
    ! [E: element, C: collection] : count(add(E,C)) = $sum(count(C),1) ).
tff(count_two, conjecture, count(add(a,add(b,empty))) = 2 ).
%------------------------------------------------------------------------------
