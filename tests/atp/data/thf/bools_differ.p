%------------------------------------------------------------------------------
% File     : bools_differ.p
% Domain   : Higher-order (TH0)
% Problem  : $i has one element, so all Booleans are equal (false)
% Status   : CounterSatisfiable
% Comments : $o always has two elements.  An encoding that erased $o into
%            one domain with $i, without the tags of a nonmonotonic sort,
%            would prove this.  It must not come out Theorem, nor
%            CounterSatisfiable: a first-order model is no Henkin model.
%------------------------------------------------------------------------------
thf(i_one, axiom, ! [X: $i, Y: $i] : (X = Y)).
thf(goal, conjecture, ! [P: $o, Q: $o] : (P = Q)).
%------------------------------------------------------------------------------
