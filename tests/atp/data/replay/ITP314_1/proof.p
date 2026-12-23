% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(f40, axiom, ~ (real_less('c$',real_0)), file('input', axiom40)).
fof(f40_nnf, plain, ~(real_less('c$',real_0)), inference(nnf_transformation, [status(thm)], [f40])).
fof(f40_sk, plain, ~(real_less('c$',real_0)), inference(skolemisation, [status(esa)], [f40_nnf])).
cnf(c77, plain, ~real_less('c$',real_0), inference(cnf_transformation, [status(esa)], [f40_sk])).
fof(f35, axiom, (! [A__questionmark_v0] : ((~ (real_less(A__questionmark_v0,real_0)) & (! [A__questionmark_v1] : ((tag_sort1(A__questionmark_v1) = A__questionmark_v1) => ('member$'(A__questionmark_v1,'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))) => ~ (real_less(A__questionmark_v0,'fun_app$i'('norm$','prod$'('uu$'(A__questionmark_v1),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$'))))))))) => 'thesis$')), file('input', axiom35)).
fof(f35_nnf, plain, ! [A__questionmark_v0] : (((real_less(A__questionmark_v0,real_0) | ? [A__questionmark_v1] : ((tag_sort1(A__questionmark_v1) = A__questionmark_v1 & ('member$'(A__questionmark_v1,'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))) & real_less(A__questionmark_v0,'fun_app$i'('norm$','prod$'('uu$'(A__questionmark_v1),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$')))))))) | 'thesis$')), inference(nnf_transformation, [status(thm)], [f35])).
fof(f35_sk, plain, ! [A__questionmark_v0] : (((real_less(A__questionmark_v0,real_0) | (tag_sort1(sk0(A__questionmark_v0)) = sk0(A__questionmark_v0) & ('member$'(sk0(A__questionmark_v0),'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))) & real_less(A__questionmark_v0,'fun_app$i'('norm$','prod$'('uu$'(sk0(A__questionmark_v0)),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$'))))))) | 'thesis$')), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f35_nnf])).
cnf(c68, plain, real_less(X0,real_0) | 'thesis$' | 'member$'(sk0(X0),'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))), inference(cnf_transformation, [status(esa)], [f35_sk])).
fof(f34, conjecture, 'thesis$', file('input', conjecture34)).
fof(f34_neg, negated_conjecture, ~('thesis$'), inference(negated_conjecture, [status(cth)], [f34])).
fof(f34_nnf, plain, ~('thesis$'), inference(nnf_transformation, [status(thm)], [f34_neg])).
fof(f34_sk, plain, ~('thesis$'), inference(skolemisation, [status(esa)], [f34_nnf])).
cnf(c66, plain, ~'thesis$', inference(cnf_transformation, [status(esa)], [f34_sk])).
cnf(p564, plain, real_less(X0,real_0) | 'member$'(sk0(X0),'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))), inference(resolution, [status(thm)], [c68, c66])).
fof(f165, axiom, (! [A__questionmark_v0,A__questionmark_v1] : 'prod$f'('uuk$'(A__questionmark_v0),A__questionmark_v1) = 'fun_app$i'('norm$','prod$'(A__questionmark_v0,A__questionmark_v1))), file('input', axiom172)).
fof(f165_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1] : ('prod$f'('uuk$'(A__questionmark_v0),A__questionmark_v1) = 'fun_app$i'('norm$','prod$'(A__questionmark_v0,A__questionmark_v1))), inference(nnf_transformation, [status(thm)], [f165])).
fof(f165_sk, plain, ! [A__questionmark_v0,A__questionmark_v1] : ('prod$f'('uuk$'(A__questionmark_v0),A__questionmark_v1) = 'fun_app$i'('norm$','prod$'(A__questionmark_v0,A__questionmark_v1))), inference(skolemisation, [status(esa)], [f165_nnf])).
cnf(c360, plain, 'prod$f'('uuk$'(X0),X1) = 'fun_app$i'('norm$','prod$'(X0,X1)), inference(cnf_transformation, [status(esa)], [f165_sk])).
fof(f41, axiom, (! [A__questionmark_v0] : ('member$'(A__questionmark_v0,'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))) => ~ (real_less('c$','fun_app$i'('norm$','prod$'('uu$'(A__questionmark_v0),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$'))))))), file('input', axiom41)).
fof(f41_nnf, plain, ! [A__questionmark_v0] : ((~('member$'(A__questionmark_v0,'closed_segment$'('zero$','fun_app$'('of_nat$','n$')))) | ~(real_less('c$','fun_app$i'('norm$','prod$'('uu$'(A__questionmark_v0),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$'))))))), inference(nnf_transformation, [status(thm)], [f41])).
fof(f41_sk, plain, ! [A__questionmark_v0] : ((~('member$'(A__questionmark_v0,'closed_segment$'('zero$','fun_app$'('of_nat$','n$')))) | ~(real_less('c$','fun_app$i'('norm$','prod$'('uu$'(A__questionmark_v0),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$'))))))), inference(skolemisation, [status(esa)], [f41_nnf])).
cnf(c78, plain, ~'member$'(X0,'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))) | ~real_less('c$','fun_app$i'('norm$','prod$'('uu$'(X0),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$')))), inference(cnf_transformation, [status(esa)], [f41_sk])).
cnf(p3289, plain, ~'member$'(X0,'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))) | ~real_less('c$','prod$f'('uuk$'('uu$'(X0)),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$'))), inference(demodulation, [status(thm)], [c360, c78])).
cnf(c69, plain, real_less(X0,real_0) | 'thesis$' | real_less(X0,'fun_app$i'('norm$','prod$'('uu$'(sk0(X0)),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$')))), inference(cnf_transformation, [status(esa)], [f35_sk])).
cnf(p565, plain, real_less(X0,real_0) | real_less(X0,'fun_app$i'('norm$','prod$'('uu$'(sk0(X0)),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$')))), inference(resolution, [status(thm)], [c69, c66])).
cnf(p1026, plain, real_less(X0,real_0) | real_less(X0,'prod$f'('uuk$'('uu$'(sk0(X0))),'atLeastAtMost$'('fun_app$p'('nat$',int_1),'n$'))), inference(demodulation, [status(thm)], [c360, p565])).
cnf(p3290, plain, ~'member$'(sk0('c$'),'closed_segment$'('zero$','fun_app$'('of_nat$','n$'))) | real_less('c$',real_0), inference(resolution, [status(thm)], [p3289, p1026])).
cnf(p3291, plain, real_less('c$',real_0), inference(resolution, [status(thm)], [p564, p3290])).
cnf(p3292, plain, $false, inference(resolution, [status(thm)], [c77, p3291])).
% SZS output end Proof for input
% SZS output end Proof for input
