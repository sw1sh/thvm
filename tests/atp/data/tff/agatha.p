%------------------------------------------------------------------------------
% File     : agatha.p
% Domain   : Typed first-order (TF0)
% Problem  : Who killed Aunt Agatha? (Pelletier 55, one sort)
% English  : Someone in Dreadbury Mansion killed Aunt Agatha; Agatha, the
%            butler and Charles live there and are the only ones who do.
%            A killer hates and is no richer than the victim; Charles hates
%            no one Agatha hates; Agatha hates everyone but the butler; the
%            butler hates everyone not richer than Agatha and everyone
%            Agatha hates; no one hates everyone.  Agatha killed herself.
% Status   : Theorem
% Comments : One sort: the erasure is exact without tags.
%------------------------------------------------------------------------------
tff(person_type, type, person: $tType).
tff(agatha_decl, type, agatha: person).
tff(butler_decl, type, butler: person).
tff(charles_decl, type, charles: person).
tff(lives_decl, type, lives: person > $o).
tff(killed_decl, type, killed: (person * person) > $o).
tff(hates_decl, type, hates: (person * person) > $o).
tff(richer_decl, type, richer: (person * person) > $o).
tff(someone_killed, axiom, ?[X: person]: (lives(X) & killed(X, agatha))).
tff(only_three, axiom,
    ![X: person]: (lives(X) => (X = agatha | X = butler | X = charles))).
tff(lives_agatha, axiom, lives(agatha)).
tff(lives_butler, axiom, lives(butler)).
tff(lives_charles, axiom, lives(charles)).
tff(killer_hates, axiom, ![X: person, Y: person]: (killed(X, Y) => hates(X, Y))).
tff(killer_poorer, axiom, ![X: person, Y: person]: (killed(X, Y) => ~ richer(X, Y))).
tff(charles_hates, axiom, ![X: person]: (hates(agatha, X) => ~ hates(charles, X))).
tff(agatha_hates, axiom, ![X: person]: (X != butler => hates(agatha, X))).
tff(butler_hates_poorer, axiom, ![X: person]: (~ richer(X, agatha) => hates(butler, X))).
tff(butler_hates_hated, axiom, ![X: person]: (hates(agatha, X) => hates(butler, X))).
tff(no_one_hates_all, axiom, ![X: person]: ?[Y: person]: ~ hates(X, Y)).
tff(agatha_not_butler, axiom, agatha != butler).
tff(agatha_killed_herself, conjecture, killed(agatha, agatha)).
%------------------------------------------------------------------------------
