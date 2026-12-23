% SZS status Unsatisfiable for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(f46, axiom, (! [A__questionmark_t1u0_79:c_type,A__questionmark_pu112_80:c_unsorted] : ~ ($less(address(c_sort(pointer(A__questionmark_t1u0_79),A__questionmark_pu112_80)),0))), file('input', formula_47)).
tff(c75, plain, (! [X0:c_type,X1:c_unsorted] : ~ ($less(address(c_sort(pointer(X0),X1)),0))), inference(cnf_transformation, [status(thm)], [f46])).
tff(f47, axiom, (! [A__questionmark_t1u0_81:c_type,A__questionmark_pu115_82:c_unsorted,A__questionmark_iu114_83:$int,A__questionmark_ju113_84:$int] : ($less(address(c_sort(pointer(A__questionmark_t1u0_81),shift(c_sort(pointer(A__questionmark_t1u0_81),A__questionmark_pu115_82),A__questionmark_iu114_83))),address(c_sort(pointer(A__questionmark_t1u0_81),shift(c_sort(pointer(A__questionmark_t1u0_81),A__questionmark_pu115_82),A__questionmark_ju113_84)))) <=> $less(A__questionmark_iu114_83,A__questionmark_ju113_84))), inference(theory_normalization, [status(thm)], [file('input', formula_48)])).
tff(c77, plain, (! [X0:c_type,X1:c_unsorted,X2:$int,X3:$int] : ($less(address(c_sort(pointer(X0),shift(c_sort(pointer(X0),X1),X2))),address(c_sort(pointer(X0),shift(c_sort(pointer(X0),X1),X3)))) | ~ ($less(X2,X3)))), inference(cnf_transformation, [status(thm)], [f47])).
tff(f49, axiom, (! [A__questionmark_t1u0_89:c_type,A__questionmark_pu119_90:c_unsorted] : c_sort(pointer(A__questionmark_t1u0_89),shift(c_sort(pointer(A__questionmark_t1u0_89),A__questionmark_pu119_90),0)) = c_sort(pointer(A__questionmark_t1u0_89),A__questionmark_pu119_90)), inference(theory_normalization, [status(thm)], [file('input', formula_50)])).
tff(c80, plain, (! [X0:c_type,X1:c_unsorted] : c_sort(pointer(X0),shift(c_sort(pointer(X0),X1),0)) = c_sort(pointer(X0),X1)), inference(cnf_transformation, [status(thm)], [f49])).
tff(p1430, plain, (! [X0:c_type,X1:c_unsorted,X2:$int] : ($less(address(c_sort(pointer(X0),shift(c_sort(pointer(X0),X1),X2))),address(c_sort(pointer(X0),X1))) | ~ ($less(X2,0)))), inference(superposition, [status(thm)], [c77, c80])).
tff(f45, axiom, (! [A__questionmark_t1u0_78:c_type] : address(c_sort(pointer(A__questionmark_t1u0_78),null)) = 0), file('input', formula_46)).
tff(c74, plain, (! [X0:c_type] : address(c_sort(pointer(X0),null)) = 0), inference(cnf_transformation, [status(thm)], [f45])).
tff(p6736, plain, (! [X0:c_type,X1:$int] : ($less(address(c_sort(pointer(X0),shift(c_sort(pointer(X0),null),X1))),0) | ~ ($less(X1,0)))), inference(superposition, [status(thm)], [p1430, c74])).
tff(p6737, plain, (! [X0:$int] : ~ ($less(X0,0))), inference(resolution, [status(thm)], [c75, p6736])).
tff(f179, axiom, (! [X:$int,Y:$int,Z:$int] : ($less(X,Y) => $less($sum(X,Z),$sum(Y,Z)))), introduced(theory_axiom, [])).
tff(c297, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(X0,X1)) | $less($sum(X0,X2),$sum(X1,X2)))), inference(cnf_transformation, [status(thm)], [f179])).
tff(f198, axiom, $sum(-1,1) = 0, introduced(theory_axiom, [])).
tff(f198_nnf, plain, $sum(-1,1) = 0, inference(nnf_transformation, [status(thm)], [f198])).
tff(c316, plain, $sum(-1,1) = 0, inference(cnf_transformation, [status(esa)], [f198_nnf])).
tff(p775, plain, (! [X0:$int] : ($less($sum(X0,1),0) | ~ ($less(X0,-1)))), inference(superposition, [status(thm)], [c297, c316])).
tff(f180, axiom, (! [X:$int,Y:$int] : ($less(X,Y) | $less(Y,$sum(X,1)))), introduced(theory_axiom, [])).
tff(c298, plain, (! [X0:$int,X1:$int] : ($less(X0,X1) | $less(X1,$sum(X0,1)))), inference(cnf_transformation, [status(thm)], [f180])).
tff(f170, axiom, (! [X:$int,Y:$int] : ~ (($less(X,Y) & $less(Y,X)))), introduced(theory_axiom, [])).
tff(c288, plain, (! [X0:$int,X1:$int] : (~ ($less(X0,X1)) | ~ ($less(X1,X0)))), inference(cnf_transformation, [status(thm)], [f170])).
tff(p467, plain, (! [X0:$int,X1:$int] : ($less(X0,X1) | ~ ($less($sum(X0,1),X1)))), inference(resolution, [status(thm)], [c298, c288])).
tff(p3799, plain, (! [X0:$int] : (~ ($less(X0,-1)) | $less(X0,0))), inference(resolution, [status(thm)], [p775, p467])).
tff(f196, axiom, $sum(-2,1) = -1, introduced(theory_axiom, [])).
tff(f196_nnf, plain, $sum(-2,1) = -1, inference(nnf_transformation, [status(thm)], [f196])).
tff(c314, plain, $sum(-2,1) = -1, inference(cnf_transformation, [status(esa)], [f196_nnf])).
tff(p470, plain, (! [X0:$int] : ($less(X0,-1) | $less(-2,X0))), inference(superposition, [status(thm)], [c298, c314])).
tff(p4509, plain, (! [X0:$int] : ($less(X0,0) | $less(-2,X0))), inference(resolution, [status(thm)], [p3799, p470])).
tff(p6738, plain, (! [X0:$int] : $less(-2,X0)), inference(resolution, [status(thm)], [p6737, p4509])).
tff(p6739, plain, $false, inference(evaluation, [status(thm)], [p6738, theory(arithmetic)])).
% SZS output end Proof for input
% SZS output end Proof for input
