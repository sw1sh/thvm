% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(sdef75, definition, (spl75 <=> (! [X0] : ('image$e'('i$',X0) != 'top$'))), introduced(definition, [new_symbols(naming, [spl75])], [avatar_definition])).
cnf(p527382, plain, ('image$e'('i$',X0) != 'top$' | ~spl75), inference(avatar_component_clause, [status(thm)], [sdef75])).
fof(f195, axiom, (! [A__questionmark_v0] : ('image$e'(A__questionmark_v0,'top$a') = 'top$' <=> (! [A__questionmark_v1] : ((tag_sort1(A__questionmark_v1) = A__questionmark_v1) => (? [A__questionmark_v2] : (tag_sort2(A__questionmark_v2) = A__questionmark_v2 & tag_sort1(A__questionmark_v1) = 'fun_app$d'(A__questionmark_v0,A__questionmark_v2))))))), file('input', axiom195)).
fof(f195_nnf, plain, ! [A__questionmark_v0] : ((('image$e'(A__questionmark_v0,'top$a') != 'top$' | ! [A__questionmark_v1] : ((tag_sort1(A__questionmark_v1) != A__questionmark_v1 | ? [A__questionmark_v2] : ((tag_sort2(A__questionmark_v2) = A__questionmark_v2 & tag_sort1(A__questionmark_v1) = 'fun_app$d'(A__questionmark_v0,A__questionmark_v2)))))) & ('image$e'(A__questionmark_v0,'top$a') = 'top$' | ? [A__questionmark_v1] : ((tag_sort1(A__questionmark_v1) = A__questionmark_v1 & ! [A__questionmark_v2] : ((tag_sort2(A__questionmark_v2) != A__questionmark_v2 | tag_sort1(A__questionmark_v1) != 'fun_app$d'(A__questionmark_v0,A__questionmark_v2)))))))), inference(nnf_transformation, [status(thm)], [f195])).
fof(f195_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,X4] : ((('image$e'(A__questionmark_v0,'top$a') != 'top$' | (tag_sort1(A__questionmark_v1) != A__questionmark_v1 | (tag_sort2(sk47(A__questionmark_v0,A__questionmark_v1)) = sk47(A__questionmark_v0,A__questionmark_v1) & tag_sort1(A__questionmark_v1) = 'fun_app$d'(A__questionmark_v0,sk47(A__questionmark_v0,A__questionmark_v1))))) & ('image$e'(A__questionmark_v0,'top$a') = 'top$' | (tag_sort1(sk48(A__questionmark_v0)) = sk48(A__questionmark_v0) & (tag_sort2(X4) != X4 | tag_sort1(sk48(A__questionmark_v0)) != 'fun_app$d'(A__questionmark_v0,X4)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk47,sk48])], [f195_nnf])).
cnf(c333, plain, 'image$e'(X0,'top$a') = 'top$' | tag_sort2(X4) != X4 | tag_sort1(sk48(X0)) != 'fun_app$d'(X0,X4), inference(cnf_transformation, [status(esa)], [f195_sk])).
fof(f389, axiom, 'fun_app$i'('comp$b'('i$'),'j$') = 'id$a', file('input', axiom389)).
fof(f389_nnf, plain, 'fun_app$i'('comp$b'('i$'),'j$') = 'id$a', inference(nnf_transformation, [status(thm)], [f389])).
cnf(c628, plain, 'fun_app$i'('comp$b'('i$'),'j$') = 'id$a', inference(cnf_transformation, [status(esa)], [f389_nnf])).
fof(f691, axiom, ! [X1,X2] : tag_sort11('fun_app$i'(X1,X2)) = 'fun_app$i'(X1,X2), introduced(definition, [new_symbols(definition, [tag_sort11])])).
fof(f691_nnf, plain, ! [X1,X2] : (tag_sort11('fun_app$i'(X1,X2)) = 'fun_app$i'(X1,X2)), inference(nnf_transformation, [status(thm)], [f691])).
fof(f691_sk, plain, ! [X1,X2] : (tag_sort11('fun_app$i'(X1,X2)) = 'fun_app$i'(X1,X2)), inference(skolemisation, [status(esa)], [f691_nnf])).
cnf(c1088, plain, tag_sort11('fun_app$i'(X0,X1)) = 'fun_app$i'(X0,X1), inference(cnf_transformation, [status(esa)], [f691_sk])).
fof(f695, axiom, tag_sort11('id$a') = 'id$a', introduced(definition, [new_symbols(definition, [tag_sort11])])).
fof(f695_nnf, plain, tag_sort11('id$a') = 'id$a', inference(nnf_transformation, [status(thm)], [f695])).
cnf(c1092, plain, tag_sort11('id$a') = 'id$a', inference(cnf_transformation, [status(esa)], [f695_nnf])).
cnf(p1551_f0, plain, tag_sort11('id$a') = 'fun_app$i'('comp$b'('i$'),'j$'), inference(superposition, [status(thm)], [c628, c1088])).
cnf(p1551, plain, 'id$a' = 'fun_app$i'('comp$b'('i$'),'j$'), inference(demodulation, [status(thm)], [p1551_f0, c1092])).
fof(f7, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : 'fun_app$h'('fun_app$i'('comp$b'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$d'(A__questionmark_v0,'fun_app$g'(A__questionmark_v1,A__questionmark_v2))), file('input', axiom7)).
fof(f7_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('fun_app$h'('fun_app$i'('comp$b'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$d'(A__questionmark_v0,'fun_app$g'(A__questionmark_v1,A__questionmark_v2))), inference(nnf_transformation, [status(thm)], [f7])).
fof(f7_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('fun_app$h'('fun_app$i'('comp$b'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$d'(A__questionmark_v0,'fun_app$g'(A__questionmark_v1,A__questionmark_v2))), inference(skolemisation, [status(esa)], [f7_nnf])).
cnf(c8, plain, 'fun_app$h'('fun_app$i'('comp$b'(X0),X1),X2) = 'fun_app$d'(X0,'fun_app$g'(X1,X2)), inference(cnf_transformation, [status(esa)], [f7_sk])).
fof(f424, axiom, (! [A__questionmark_v0] : 'fun_app$h'('id$a',A__questionmark_v0) = tag_sort1(A__questionmark_v0)), file('input', axiom424)).
fof(f424_nnf, plain, ! [A__questionmark_v0] : ('fun_app$h'('id$a',A__questionmark_v0) = tag_sort1(A__questionmark_v0)), inference(nnf_transformation, [status(thm)], [f424])).
fof(f424_sk, plain, ! [A__questionmark_v0] : ('fun_app$h'('id$a',A__questionmark_v0) = tag_sort1(A__questionmark_v0)), inference(skolemisation, [status(esa)], [f424_nnf])).
cnf(c666, plain, 'fun_app$h'('id$a',X0) = tag_sort1(X0), inference(cnf_transformation, [status(esa)], [f424_sk])).
cnf(p1557_f0, plain, 'fun_app$h'('id$a',X0) = 'fun_app$d'('i$','fun_app$g'('j$',X0)), inference(superposition, [status(thm)], [p1551, c8])).
cnf(p1557, plain, tag_sort1(X0) = 'fun_app$d'('i$','fun_app$g'('j$',X0)), inference(demodulation, [status(thm)], [p1557_f0, c666])).
fof(f646, axiom, ! [X1,X2] : tag_sort2('fun_app$g'(X1,X2)) = 'fun_app$g'(X1,X2), introduced(definition, [new_symbols(definition, [tag_sort2])])).
fof(f646_nnf, plain, ! [X1,X2] : (tag_sort2('fun_app$g'(X1,X2)) = 'fun_app$g'(X1,X2)), inference(nnf_transformation, [status(thm)], [f646])).
fof(f646_sk, plain, ! [X1,X2] : (tag_sort2('fun_app$g'(X1,X2)) = 'fun_app$g'(X1,X2)), inference(skolemisation, [status(esa)], [f646_nnf])).
cnf(c1043, plain, tag_sort2('fun_app$g'(X0,X1)) = 'fun_app$g'(X0,X1), inference(cnf_transformation, [status(esa)], [f646_sk])).
cnf(p2220_f0, plain, 'image$e'('i$','top$a') = 'top$' | tag_sort2('fun_app$g'('j$',sk48('i$'))) != 'fun_app$g'('j$',sk48('i$')), inference(resolution, [status(thm)], [c333, p1557])).
cnf(p2220, plain, 'image$e'('i$','top$a') = 'top$' | 'fun_app$g'('j$',sk48('i$')) != 'fun_app$g'('j$',sk48('i$')), inference(demodulation, [status(thm)], [p2220_f0, c1043])).
cnf(p2221, plain, 'image$e'('i$','top$a') = 'top$', inference(equality_resolution, [status(thm)], [p2220])).
cnf(p527635, plain, ($false | ~spl75), inference(resolution, [status(thm)], [p527382, p2221])).
cnf(sct14, plain, (~spl75), inference(avatar_contradiction_clause, [status(thm)], [p527635])).
fof(f1, conjecture, 'fun_app$a'('comp$'('f$'),'i$') = 'g$', file('input', conjecture1)).
fof(f1_neg, negated_conjecture, ~('fun_app$a'('comp$'('f$'),'i$') = 'g$'), inference(negated_conjecture, [status(cth)], [f1])).
fof(f1_nnf, plain, 'fun_app$a'('comp$'('f$'),'i$') != 'g$', inference(nnf_transformation, [status(thm)], [f1_neg])).
fof(f1_sk, plain, 'fun_app$a'('comp$'('f$'),'i$') != 'g$', inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c2, plain, 'fun_app$a'('comp$'('f$'),'i$') != 'g$', inference(cnf_transformation, [status(esa)], [f1_sk])).
fof(sdef76, definition, (spl76 <=> ('f$' = 'comp$k'('g$','j$'))), introduced(definition, [new_symbols(naming, [spl76])], [avatar_definition])).
cnf(p527383, plain, ('f$' = 'comp$k'('g$','j$') | ~spl76), inference(avatar_component_clause, [status(thm)], [sdef76])).
fof(f480, axiom, (! [A__questionmark_v0,A__questionmark_v1] : (('fun_app$i'('comp$b'(A__questionmark_v0),A__questionmark_v1) = 'id$a' & 'fun_app$f'('comp$a'(A__questionmark_v1),A__questionmark_v0) = 'id$') => 'inv_into$c'('top$a',A__questionmark_v0) = tag_sort8(A__questionmark_v1))), file('input', axiom480)).
fof(f480_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1] : ((('fun_app$i'('comp$b'(A__questionmark_v0),A__questionmark_v1) != 'id$a' | 'fun_app$f'('comp$a'(A__questionmark_v1),A__questionmark_v0) != 'id$') | 'inv_into$c'('top$a',A__questionmark_v0) = tag_sort8(A__questionmark_v1))), inference(nnf_transformation, [status(thm)], [f480])).
fof(f480_sk, plain, ! [A__questionmark_v0,A__questionmark_v1] : ((('fun_app$i'('comp$b'(A__questionmark_v0),A__questionmark_v1) != 'id$a' | 'fun_app$f'('comp$a'(A__questionmark_v1),A__questionmark_v0) != 'id$') | 'inv_into$c'('top$a',A__questionmark_v0) = tag_sort8(A__questionmark_v1))), inference(skolemisation, [status(esa)], [f480_nnf])).
cnf(c726, plain, 'fun_app$i'('comp$b'(X0),X1) != 'id$a' | 'fun_app$f'('comp$a'(X1),X0) != 'id$' | 'inv_into$c'('top$a',X0) = tag_sort8(X1), inference(cnf_transformation, [status(esa)], [f480_sk])).
fof(f680, axiom, tag_sort8('j$') = 'j$', introduced(definition, [new_symbols(definition, [tag_sort8])])).
fof(f680_nnf, plain, tag_sort8('j$') = 'j$', inference(nnf_transformation, [status(thm)], [f680])).
cnf(c1077, plain, tag_sort8('j$') = 'j$', inference(cnf_transformation, [status(esa)], [f680_nnf])).
fof(f388, axiom, 'fun_app$f'('comp$a'('j$'),'i$') = 'id$', file('input', axiom388)).
fof(f388_nnf, plain, 'fun_app$f'('comp$a'('j$'),'i$') = 'id$', inference(nnf_transformation, [status(thm)], [f388])).
cnf(c627, plain, 'fun_app$f'('comp$a'('j$'),'i$') = 'id$', inference(cnf_transformation, [status(esa)], [f388_nnf])).
cnf(p6218_f0, plain, 'fun_app$f'('comp$a'('j$'),'i$') != 'id$' | 'inv_into$c'('top$a','i$') = tag_sort8('j$'), inference(resolution, [status(thm)], [c726, c628])).
cnf(p6218_f1, plain, 'fun_app$f'('comp$a'('j$'),'i$') != 'id$' | 'inv_into$c'('top$a','i$') = 'j$', inference(demodulation, [status(thm)], [p6218_f0, c1077])).
cnf(p6218, plain, 'id$' != 'id$' | 'inv_into$c'('top$a','i$') = 'j$', inference(demodulation, [status(thm)], [p6218_f1, c627])).
cnf(p6219, plain, 'inv_into$c'('top$a','i$') = 'j$', inference(equality_resolution, [status(thm)], [p6218])).
fof(f289, axiom, (! [A__questionmark_v0,A__questionmark_v1] : ('inj_on$e'(A__questionmark_v0,'top$a') => 'fun_app$a'('comp$'('comp$k'(A__questionmark_v1,'inv_into$c'('top$a',A__questionmark_v0))),A__questionmark_v0) = tag_sort12(A__questionmark_v1))), file('input', axiom289)).
fof(f289_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1] : ((~('inj_on$e'(A__questionmark_v0,'top$a')) | 'fun_app$a'('comp$'('comp$k'(A__questionmark_v1,'inv_into$c'('top$a',A__questionmark_v0))),A__questionmark_v0) = tag_sort12(A__questionmark_v1))), inference(nnf_transformation, [status(thm)], [f289])).
fof(f289_sk, plain, ! [A__questionmark_v0,A__questionmark_v1] : ((~('inj_on$e'(A__questionmark_v0,'top$a')) | 'fun_app$a'('comp$'('comp$k'(A__questionmark_v1,'inv_into$c'('top$a',A__questionmark_v0))),A__questionmark_v0) = tag_sort12(A__questionmark_v1))), inference(skolemisation, [status(esa)], [f289_nnf])).
cnf(c490, plain, ~'inj_on$e'(X0,'top$a') | 'fun_app$a'('comp$'('comp$k'(X1,'inv_into$c'('top$a',X0))),X0) = tag_sort12(X1), inference(cnf_transformation, [status(esa)], [f289_sk])).
fof(f454, axiom, (! [A__questionmark_v0] : 'inj_on$c'('id$',A__questionmark_v0)), file('input', axiom454)).
fof(f454_nnf, plain, ! [A__questionmark_v0] : ('inj_on$c'('id$',A__questionmark_v0)), inference(nnf_transformation, [status(thm)], [f454])).
fof(f454_sk, plain, ! [A__questionmark_v0] : ('inj_on$c'('id$',A__questionmark_v0)), inference(skolemisation, [status(esa)], [f454_nnf])).
cnf(c700, plain, 'inj_on$c'('id$',X0), inference(cnf_transformation, [status(esa)], [f454_sk])).
fof(f185, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('inj_on$c'('fun_app$f'('comp$a'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) => 'inj_on$e'(A__questionmark_v1,A__questionmark_v2))), file('input', axiom185)).
fof(f185_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ((~('inj_on$c'('fun_app$f'('comp$a'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2)) | 'inj_on$e'(A__questionmark_v1,A__questionmark_v2))), inference(nnf_transformation, [status(thm)], [f185])).
fof(f185_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ((~('inj_on$c'('fun_app$f'('comp$a'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2)) | 'inj_on$e'(A__questionmark_v1,A__questionmark_v2))), inference(skolemisation, [status(esa)], [f185_nnf])).
cnf(c308, plain, ~'inj_on$c'('fun_app$f'('comp$a'(X0),X1),X2) | 'inj_on$e'(X1,X2), inference(cnf_transformation, [status(esa)], [f185_sk])).
cnf(p2096, plain, ~'inj_on$c'('id$',X0) | 'inj_on$e'('i$',X0), inference(superposition, [status(thm)], [c627, c308])).
cnf(p2097, plain, 'inj_on$e'('i$',X0), inference(resolution, [status(thm)], [c700, p2096])).
cnf(p3553, plain, 'fun_app$a'('comp$'('comp$k'(X0,'inv_into$c'('top$a','i$'))),'i$') = tag_sort12(X0), inference(resolution, [status(thm)], [c490, p2097])).
cnf(p106852, plain, 'fun_app$a'('comp$'('comp$k'(X0,'j$')),'i$') = tag_sort12(X0), inference(demodulation, [status(thm)], [p6219, p3553])).
fof(f697, axiom, tag_sort12('g$') = 'g$', introduced(definition, [new_symbols(definition, [tag_sort12])])).
fof(f697_nnf, plain, tag_sort12('g$') = 'g$', inference(nnf_transformation, [status(thm)], [f697])).
cnf(c1094, plain, tag_sort12('g$') = 'g$', inference(cnf_transformation, [status(esa)], [f697_nnf])).
cnf(p528328_f0, plain, ('fun_app$a'('comp$'('f$'),'i$') = tag_sort12('g$') | ~spl76), inference(superposition, [status(thm)], [p527383, p106852])).
cnf(p528328, plain, ('fun_app$a'('comp$'('f$'),'i$') = 'g$' | ~spl76), inference(demodulation, [status(thm)], [p528328_f0, c1094])).
cnf(p528329, plain, ($false | ~spl76), inference(resolution, [status(thm)], [c2, p528328])).
cnf(sct15, plain, (~spl76), inference(avatar_contradiction_clause, [status(thm)], [p528329])).
fof(f18, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : 'comp$j'(A__questionmark_v0,'fun_app$f'('comp$a'(A__questionmark_v1),A__questionmark_v2)) = 'fun_app$a'('comp$'('comp$k'(A__questionmark_v0,A__questionmark_v1)),A__questionmark_v2)), file('input', axiom18)).
fof(f18_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('comp$j'(A__questionmark_v0,'fun_app$f'('comp$a'(A__questionmark_v1),A__questionmark_v2)) = 'fun_app$a'('comp$'('comp$k'(A__questionmark_v0,A__questionmark_v1)),A__questionmark_v2)), inference(nnf_transformation, [status(thm)], [f18])).
fof(f18_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('comp$j'(A__questionmark_v0,'fun_app$f'('comp$a'(A__questionmark_v1),A__questionmark_v2)) = 'fun_app$a'('comp$'('comp$k'(A__questionmark_v0,A__questionmark_v1)),A__questionmark_v2)), inference(skolemisation, [status(esa)], [f18_nnf])).
cnf(c19, plain, 'comp$j'(X0,'fun_app$f'('comp$a'(X1),X2)) = 'fun_app$a'('comp$'('comp$k'(X0,X1)),X2), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(p1136, plain, 'comp$j'(X0,'id$') = 'fun_app$a'('comp$'('comp$k'(X0,'j$')),'i$'), inference(superposition, [status(thm)], [c627, c19])).
cnf(p106853, plain, 'comp$j'(X0,'id$') = tag_sort12(X0), inference(demodulation, [status(thm)], [p106852, p1136])).
fof(f5, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : 'fun_app$b'('fun_app$a'('comp$'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$c'(A__questionmark_v0,'fun_app$d'(A__questionmark_v1,A__questionmark_v2))), file('input', axiom5)).
fof(f5_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('fun_app$b'('fun_app$a'('comp$'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$c'(A__questionmark_v0,'fun_app$d'(A__questionmark_v1,A__questionmark_v2))), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('fun_app$b'('fun_app$a'('comp$'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$c'(A__questionmark_v0,'fun_app$d'(A__questionmark_v1,A__questionmark_v2))), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c6, plain, 'fun_app$b'('fun_app$a'('comp$'(X0),X1),X2) = 'fun_app$c'(X0,'fun_app$d'(X1,X2)), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p11671, plain, 'fun_app$b'('comp$j'(X0,'id$'),X1) = 'fun_app$c'('comp$k'(X0,'j$'),'fun_app$d'('i$',X1)), inference(superposition, [status(thm)], [p1136, c6])).
cnf(p431296, plain, 'fun_app$b'(tag_sort12(X0),X1) = 'fun_app$c'('comp$k'(X0,'j$'),'fun_app$d'('i$',X1)), inference(demodulation, [status(thm)], [p106853, p11671])).
fof(f97, axiom, 'image$'('f$','top$') = 'image$a'('g$','top$a'), file('input', axiom97)).
fof(f97_nnf, plain, 'image$'('f$','top$') = 'image$a'('g$','top$a'), inference(nnf_transformation, [status(thm)], [f97])).
cnf(c98, plain, 'image$'('f$','top$') = 'image$a'('g$','top$a'), inference(cnf_transformation, [status(esa)], [f97_nnf])).
fof(f66, axiom, (! [A__questionmark_v0] : 'member$a'(A__questionmark_v0,'top$')), file('input', axiom66)).
fof(f66_nnf, plain, ! [A__questionmark_v0] : ('member$a'(A__questionmark_v0,'top$')), inference(nnf_transformation, [status(thm)], [f66])).
fof(f66_sk, plain, ! [A__questionmark_v0] : ('member$a'(A__questionmark_v0,'top$')), inference(skolemisation, [status(esa)], [f66_nnf])).
cnf(c67, plain, 'member$a'(X0,'top$'), inference(cnf_transformation, [status(esa)], [f66_sk])).
fof(f193, axiom, (! [A__questionmark_v0] : ('image$f'(A__questionmark_v0,'top$') = 'top$a' <=> (! [A__questionmark_v1] : ((tag_sort2(A__questionmark_v1) = A__questionmark_v1) => (? [A__questionmark_v2] : (tag_sort1(A__questionmark_v2) = A__questionmark_v2 & tag_sort2(A__questionmark_v1) = 'fun_app$g'(A__questionmark_v0,A__questionmark_v2))))))), file('input', axiom193)).
fof(f193_nnf, plain, ! [A__questionmark_v0] : ((('image$f'(A__questionmark_v0,'top$') != 'top$a' | ! [A__questionmark_v1] : ((tag_sort2(A__questionmark_v1) != A__questionmark_v1 | ? [A__questionmark_v2] : ((tag_sort1(A__questionmark_v2) = A__questionmark_v2 & tag_sort2(A__questionmark_v1) = 'fun_app$g'(A__questionmark_v0,A__questionmark_v2)))))) & ('image$f'(A__questionmark_v0,'top$') = 'top$a' | ? [A__questionmark_v1] : ((tag_sort2(A__questionmark_v1) = A__questionmark_v1 & ! [A__questionmark_v2] : ((tag_sort1(A__questionmark_v2) != A__questionmark_v2 | tag_sort2(A__questionmark_v1) != 'fun_app$g'(A__questionmark_v0,A__questionmark_v2)))))))), inference(nnf_transformation, [status(thm)], [f193])).
fof(f193_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,X4] : ((('image$f'(A__questionmark_v0,'top$') != 'top$a' | (tag_sort2(A__questionmark_v1) != A__questionmark_v1 | (tag_sort1(sk43(A__questionmark_v0,A__questionmark_v1)) = sk43(A__questionmark_v0,A__questionmark_v1) & tag_sort2(A__questionmark_v1) = 'fun_app$g'(A__questionmark_v0,sk43(A__questionmark_v0,A__questionmark_v1))))) & ('image$f'(A__questionmark_v0,'top$') = 'top$a' | (tag_sort2(sk44(A__questionmark_v0)) = sk44(A__questionmark_v0) & (tag_sort1(X4) != X4 | tag_sort2(sk44(A__questionmark_v0)) != 'fun_app$g'(A__questionmark_v0,X4)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk43,sk44])], [f193_nnf])).
cnf(c325, plain, 'image$f'(X0,'top$') = 'top$a' | tag_sort1(X4) != X4 | tag_sort2(sk44(X0)) != 'fun_app$g'(X0,X4), inference(cnf_transformation, [status(esa)], [f193_sk])).
fof(f701, axiom, ! [X1,X2] : tag_sort13('fun_app$f'(X1,X2)) = 'fun_app$f'(X1,X2), introduced(definition, [new_symbols(definition, [tag_sort13])])).
fof(f701_nnf, plain, ! [X1,X2] : (tag_sort13('fun_app$f'(X1,X2)) = 'fun_app$f'(X1,X2)), inference(nnf_transformation, [status(thm)], [f701])).
fof(f701_sk, plain, ! [X1,X2] : (tag_sort13('fun_app$f'(X1,X2)) = 'fun_app$f'(X1,X2)), inference(skolemisation, [status(esa)], [f701_nnf])).
cnf(c1098, plain, tag_sort13('fun_app$f'(X0,X1)) = 'fun_app$f'(X0,X1), inference(cnf_transformation, [status(esa)], [f701_sk])).
fof(f705, axiom, tag_sort13('id$') = 'id$', introduced(definition, [new_symbols(definition, [tag_sort13])])).
fof(f705_nnf, plain, tag_sort13('id$') = 'id$', inference(nnf_transformation, [status(thm)], [f705])).
cnf(c1102, plain, tag_sort13('id$') = 'id$', inference(cnf_transformation, [status(esa)], [f705_nnf])).
cnf(p1620_f0, plain, tag_sort13('id$') = 'fun_app$f'('comp$a'('j$'),'i$'), inference(superposition, [status(thm)], [c627, c1098])).
cnf(p1620, plain, 'id$' = 'fun_app$f'('comp$a'('j$'),'i$'), inference(demodulation, [status(thm)], [p1620_f0, c1102])).
fof(f6, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : 'fun_app$e'('fun_app$f'('comp$a'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$g'(A__questionmark_v0,'fun_app$d'(A__questionmark_v1,A__questionmark_v2))), file('input', axiom6)).
fof(f6_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('fun_app$e'('fun_app$f'('comp$a'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$g'(A__questionmark_v0,'fun_app$d'(A__questionmark_v1,A__questionmark_v2))), inference(nnf_transformation, [status(thm)], [f6])).
fof(f6_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('fun_app$e'('fun_app$f'('comp$a'(A__questionmark_v0),A__questionmark_v1),A__questionmark_v2) = 'fun_app$g'(A__questionmark_v0,'fun_app$d'(A__questionmark_v1,A__questionmark_v2))), inference(skolemisation, [status(esa)], [f6_nnf])).
cnf(c7, plain, 'fun_app$e'('fun_app$f'('comp$a'(X0),X1),X2) = 'fun_app$g'(X0,'fun_app$d'(X1,X2)), inference(cnf_transformation, [status(esa)], [f6_sk])).
fof(f423, axiom, (! [A__questionmark_v0] : 'fun_app$e'('id$',A__questionmark_v0) = tag_sort2(A__questionmark_v0)), file('input', axiom423)).
fof(f423_nnf, plain, ! [A__questionmark_v0] : ('fun_app$e'('id$',A__questionmark_v0) = tag_sort2(A__questionmark_v0)), inference(nnf_transformation, [status(thm)], [f423])).
fof(f423_sk, plain, ! [A__questionmark_v0] : ('fun_app$e'('id$',A__questionmark_v0) = tag_sort2(A__questionmark_v0)), inference(skolemisation, [status(esa)], [f423_nnf])).
cnf(c665, plain, 'fun_app$e'('id$',X0) = tag_sort2(X0), inference(cnf_transformation, [status(esa)], [f423_sk])).
cnf(p1621_f0, plain, 'fun_app$e'('id$',X0) = 'fun_app$g'('j$','fun_app$d'('i$',X0)), inference(superposition, [status(thm)], [p1620, c7])).
cnf(p1621, plain, tag_sort2(X0) = 'fun_app$g'('j$','fun_app$d'('i$',X0)), inference(demodulation, [status(thm)], [p1621_f0, c665])).
fof(f640, axiom, ! [X1,X2] : tag_sort1('fun_app$d'(X1,X2)) = 'fun_app$d'(X1,X2), introduced(definition, [new_symbols(definition, [tag_sort1])])).
fof(f640_nnf, plain, ! [X1,X2] : (tag_sort1('fun_app$d'(X1,X2)) = 'fun_app$d'(X1,X2)), inference(nnf_transformation, [status(thm)], [f640])).
fof(f640_sk, plain, ! [X1,X2] : (tag_sort1('fun_app$d'(X1,X2)) = 'fun_app$d'(X1,X2)), inference(skolemisation, [status(esa)], [f640_nnf])).
cnf(c1037, plain, tag_sort1('fun_app$d'(X0,X1)) = 'fun_app$d'(X0,X1), inference(cnf_transformation, [status(esa)], [f640_sk])).
cnf(p2169_f0, plain, 'image$f'('j$','top$') = 'top$a' | tag_sort1('fun_app$d'('i$',sk44('j$'))) != 'fun_app$d'('i$',sk44('j$')), inference(resolution, [status(thm)], [c325, p1621])).
cnf(p2169, plain, 'image$f'('j$','top$') = 'top$a' | 'fun_app$d'('i$',sk44('j$')) != 'fun_app$d'('i$',sk44('j$')), inference(demodulation, [status(thm)], [p2169_f0, c1037])).
cnf(p2170, plain, 'image$f'('j$','top$') = 'top$a', inference(equality_resolution, [status(thm)], [p2169])).
fof(f222, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : 'image$a'(A__questionmark_v0,'image$f'(A__questionmark_v1,A__questionmark_v2)) = 'image$'('comp$k'(A__questionmark_v0,A__questionmark_v1),A__questionmark_v2)), file('input', axiom222)).
fof(f222_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('image$a'(A__questionmark_v0,'image$f'(A__questionmark_v1,A__questionmark_v2)) = 'image$'('comp$k'(A__questionmark_v0,A__questionmark_v1),A__questionmark_v2)), inference(nnf_transformation, [status(thm)], [f222])).
fof(f222_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('image$a'(A__questionmark_v0,'image$f'(A__questionmark_v1,A__questionmark_v2)) = 'image$'('comp$k'(A__questionmark_v0,A__questionmark_v1),A__questionmark_v2)), inference(skolemisation, [status(esa)], [f222_nnf])).
cnf(c381, plain, 'image$a'(X0,'image$f'(X1,X2)) = 'image$'('comp$k'(X0,X1),X2), inference(cnf_transformation, [status(esa)], [f222_sk])).
cnf(p2703, plain, 'image$a'(X0,'top$a') = 'image$'('comp$k'(X0,'j$'),'top$'), inference(superposition, [status(thm)], [p2170, c381])).
fof(f93, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3] : ((A__questionmark_v0 = 'fun_app$c'(A__questionmark_v1,A__questionmark_v2) & 'member$a'(A__questionmark_v2,A__questionmark_v3)) => 'member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v3)))), file('input', axiom93)).
fof(f93_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3] : (((A__questionmark_v0 != 'fun_app$c'(A__questionmark_v1,A__questionmark_v2) | ~('member$a'(A__questionmark_v2,A__questionmark_v3))) | 'member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v3)))), inference(nnf_transformation, [status(thm)], [f93])).
fof(f93_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3] : (((A__questionmark_v0 != 'fun_app$c'(A__questionmark_v1,A__questionmark_v2) | ~('member$a'(A__questionmark_v2,A__questionmark_v3))) | 'member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v3)))), inference(skolemisation, [status(esa)], [f93_nnf])).
cnf(c94_pre, plain, X0 != 'fun_app$c'(X1,X2) | ~'member$a'(X2,X3) | 'member$'(X0,'image$'(X1,X3)), inference(cnf_transformation, [status(esa)], [f93_sk])).
cnf(c94, plain, ~'member$a'(X2,X3) | 'member$'('fun_app$c'(X1,X2),'image$'(X1,X3)), inference(equality_resolution_with_deletion, [status(thm)], [c94_pre])).
cnf(p3520, plain, ~'member$a'(X0,'top$') | 'member$'('fun_app$c'('comp$k'(X1,'j$'),X0),'image$a'(X1,'top$a')), inference(superposition, [status(thm)], [p2703, c94])).
cnf(p3521, plain, 'member$'('fun_app$c'('comp$k'(X0,'j$'),X1),'image$a'(X0,'top$a')), inference(resolution, [status(thm)], [c67, p3520])).
cnf(p4824, plain, 'member$'('fun_app$c'('comp$k'('g$','j$'),X0),'image$'('f$','top$')), inference(superposition, [status(thm)], [c98, p3521])).
fof(f125, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2)) <=> (? [A__questionmark_v3] : (tag_sort1(A__questionmark_v3) = A__questionmark_v3 & ('member$a'(A__questionmark_v3,A__questionmark_v2) & tag_sort3(A__questionmark_v0) = 'fun_app$c'(A__questionmark_v1,A__questionmark_v3)))))), file('input', axiom125)).
fof(f125_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : (((~('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2))) | ? [A__questionmark_v3] : ((tag_sort1(A__questionmark_v3) = A__questionmark_v3 & ('member$a'(A__questionmark_v3,A__questionmark_v2) & tag_sort3(A__questionmark_v0) = 'fun_app$c'(A__questionmark_v1,A__questionmark_v3))))) & ('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2)) | ! [A__questionmark_v3] : ((tag_sort1(A__questionmark_v3) != A__questionmark_v3 | (~('member$a'(A__questionmark_v3,A__questionmark_v2)) | tag_sort3(A__questionmark_v0) != 'fun_app$c'(A__questionmark_v1,A__questionmark_v3))))))), inference(nnf_transformation, [status(thm)], [f125])).
fof(f125_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,X4] : (((~('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2))) | (tag_sort1(sk24(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2)) = sk24(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2) & ('member$a'(sk24(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2),A__questionmark_v2) & tag_sort3(A__questionmark_v0) = 'fun_app$c'(A__questionmark_v1,sk24(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2))))) & ('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2)) | (tag_sort1(X4) != X4 | (~('member$a'(X4,A__questionmark_v2)) | tag_sort3(A__questionmark_v0) != 'fun_app$c'(A__questionmark_v1,X4)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk24])], [f125_nnf])).
cnf(c200, plain, ~'member$'(X0,'image$'(X1,X2)) | tag_sort3(X0) = 'fun_app$c'(X1,sk24(X0,X1,X2)), inference(cnf_transformation, [status(esa)], [f125_sk])).
fof(f651, axiom, ! [X1,X2] : tag_sort3('fun_app$c'(X1,X2)) = 'fun_app$c'(X1,X2), introduced(definition, [new_symbols(definition, [tag_sort3])])).
fof(f651_nnf, plain, ! [X1,X2] : (tag_sort3('fun_app$c'(X1,X2)) = 'fun_app$c'(X1,X2)), inference(nnf_transformation, [status(thm)], [f651])).
fof(f651_sk, plain, ! [X1,X2] : (tag_sort3('fun_app$c'(X1,X2)) = 'fun_app$c'(X1,X2)), inference(skolemisation, [status(esa)], [f651_nnf])).
cnf(c1048, plain, tag_sort3('fun_app$c'(X0,X1)) = 'fun_app$c'(X0,X1), inference(cnf_transformation, [status(esa)], [f651_sk])).
cnf(p5678_f0, plain, tag_sort3('fun_app$c'('comp$k'('g$','j$'),X0)) = 'fun_app$c'('f$',sk24('fun_app$c'('comp$k'('g$','j$'),X0),'f$','top$')), inference(resolution, [status(thm)], [p4824, c200])).
cnf(p5678, plain, 'fun_app$c'('comp$k'('g$','j$'),X0) = 'fun_app$c'('f$',sk24('fun_app$c'('comp$k'('g$','j$'),X0),'f$','top$')), inference(demodulation, [status(thm)], [p5678_f0, c1048])).
fof(f341, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2)) => 'fun_app$c'(A__questionmark_v1,'fun_app$l'('inv_into$'(A__questionmark_v2,A__questionmark_v1),A__questionmark_v0)) = tag_sort3(A__questionmark_v0))), file('input', axiom341)).
fof(f341_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ((~('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2))) | 'fun_app$c'(A__questionmark_v1,'fun_app$l'('inv_into$'(A__questionmark_v2,A__questionmark_v1),A__questionmark_v0)) = tag_sort3(A__questionmark_v0))), inference(nnf_transformation, [status(thm)], [f341])).
fof(f341_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ((~('member$'(A__questionmark_v0,'image$'(A__questionmark_v1,A__questionmark_v2))) | 'fun_app$c'(A__questionmark_v1,'fun_app$l'('inv_into$'(A__questionmark_v2,A__questionmark_v1),A__questionmark_v0)) = tag_sort3(A__questionmark_v0))), inference(skolemisation, [status(esa)], [f341_nnf])).
cnf(c552, plain, ~'member$'(X0,'image$'(X1,X2)) | 'fun_app$c'(X1,'fun_app$l'('inv_into$'(X2,X1),X0)) = tag_sort3(X0), inference(cnf_transformation, [status(esa)], [f341_sk])).
fof(f50, axiom, (! [A__questionmark_v0] : 'member$'('fun_app$b'('g$',A__questionmark_v0),'image$'('f$','top$'))), file('input', axiom50)).
fof(f50_nnf, plain, ! [A__questionmark_v0] : ('member$'('fun_app$b'('g$',A__questionmark_v0),'image$'('f$','top$'))), inference(nnf_transformation, [status(thm)], [f50])).
fof(f50_sk, plain, ! [A__questionmark_v0] : ('member$'('fun_app$b'('g$',A__questionmark_v0),'image$'('f$','top$'))), inference(skolemisation, [status(esa)], [f50_nnf])).
cnf(c51, plain, 'member$'('fun_app$b'('g$',X0),'image$'('f$','top$')), inference(cnf_transformation, [status(esa)], [f50_sk])).
fof(f9, axiom, (! [A__questionmark_v0] : 'fun_app$d'('i$',A__questionmark_v0) = 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$b'('g$',A__questionmark_v0))), file('input', axiom9)).
fof(f9_nnf, plain, ! [A__questionmark_v0] : ('fun_app$d'('i$',A__questionmark_v0) = 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$b'('g$',A__questionmark_v0))), inference(nnf_transformation, [status(thm)], [f9])).
fof(f9_sk, plain, ! [A__questionmark_v0] : ('fun_app$d'('i$',A__questionmark_v0) = 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$b'('g$',A__questionmark_v0))), inference(skolemisation, [status(esa)], [f9_nnf])).
cnf(c10, plain, 'fun_app$d'('i$',X0) = 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$b'('g$',X0)), inference(cnf_transformation, [status(esa)], [f9_sk])).
fof(f650, axiom, ! [X1,X2] : tag_sort3('fun_app$b'(X1,X2)) = 'fun_app$b'(X1,X2), introduced(definition, [new_symbols(definition, [tag_sort3])])).
fof(f650_nnf, plain, ! [X1,X2] : (tag_sort3('fun_app$b'(X1,X2)) = 'fun_app$b'(X1,X2)), inference(nnf_transformation, [status(thm)], [f650])).
fof(f650_sk, plain, ! [X1,X2] : (tag_sort3('fun_app$b'(X1,X2)) = 'fun_app$b'(X1,X2)), inference(skolemisation, [status(esa)], [f650_nnf])).
cnf(c1047, plain, tag_sort3('fun_app$b'(X0,X1)) = 'fun_app$b'(X0,X1), inference(cnf_transformation, [status(esa)], [f650_sk])).
cnf(p4389_f0, plain, 'fun_app$c'('f$','fun_app$l'('inv_into$'('top$','f$'),'fun_app$b'('g$',X0))) = tag_sort3('fun_app$b'('g$',X0)), inference(resolution, [status(thm)], [c552, c51])).
cnf(p4389_f1, plain, 'fun_app$c'('f$','fun_app$d'('i$',X0)) = tag_sort3('fun_app$b'('g$',X0)), inference(demodulation, [status(thm)], [p4389_f0, c10])).
cnf(p4389, plain, 'fun_app$c'('f$','fun_app$d'('i$',X0)) = 'fun_app$b'('g$',X0), inference(demodulation, [status(thm)], [p4389_f1, c1047])).
fof(f169, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : (A__questionmark_v0 = 'fun_app$c'(A__questionmark_v1,A__questionmark_v2) => 'member$'(A__questionmark_v0,'image$'(A__questionmark_v1,'top$')))), file('input', axiom169)).
fof(f169_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ((A__questionmark_v0 != 'fun_app$c'(A__questionmark_v1,A__questionmark_v2) | 'member$'(A__questionmark_v0,'image$'(A__questionmark_v1,'top$')))), inference(nnf_transformation, [status(thm)], [f169])).
fof(f169_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : ((A__questionmark_v0 != 'fun_app$c'(A__questionmark_v1,A__questionmark_v2) | 'member$'(A__questionmark_v0,'image$'(A__questionmark_v1,'top$')))), inference(skolemisation, [status(esa)], [f169_nnf])).
cnf(c276_pre, plain, X0 != 'fun_app$c'(X1,X2) | 'member$'(X0,'image$'(X1,'top$')), inference(cnf_transformation, [status(esa)], [f169_sk])).
cnf(c276, plain, 'member$'('fun_app$c'(X1,X2),'image$'(X1,'top$')), inference(equality_resolution_with_deletion, [status(thm)], [c276_pre])).
cnf(p1554_f0, plain, tag_sort3('fun_app$c'(X0,X1)) = 'fun_app$c'(X0,sk24('fun_app$c'(X0,X1),X0,'top$')), inference(resolution, [status(thm)], [c200, c276])).
cnf(p1554, plain, 'fun_app$c'(X0,X1) = 'fun_app$c'(X0,sk24('fun_app$c'(X0,X1),X0,'top$')), inference(demodulation, [status(thm)], [p1554_f0, c1048])).
fof(f291, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : (('inj_on$'(A__questionmark_v0,A__questionmark_v1) & 'member$a'(A__questionmark_v2,A__questionmark_v1)) => 'fun_app$l'('inv_into$'(A__questionmark_v1,A__questionmark_v0),'fun_app$c'(A__questionmark_v0,A__questionmark_v2)) = tag_sort1(A__questionmark_v2))), file('input', axiom291)).
fof(f291_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : (((~('inj_on$'(A__questionmark_v0,A__questionmark_v1)) | ~('member$a'(A__questionmark_v2,A__questionmark_v1))) | 'fun_app$l'('inv_into$'(A__questionmark_v1,A__questionmark_v0),'fun_app$c'(A__questionmark_v0,A__questionmark_v2)) = tag_sort1(A__questionmark_v2))), inference(nnf_transformation, [status(thm)], [f291])).
fof(f291_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2] : (((~('inj_on$'(A__questionmark_v0,A__questionmark_v1)) | ~('member$a'(A__questionmark_v2,A__questionmark_v1))) | 'fun_app$l'('inv_into$'(A__questionmark_v1,A__questionmark_v0),'fun_app$c'(A__questionmark_v0,A__questionmark_v2)) = tag_sort1(A__questionmark_v2))), inference(skolemisation, [status(esa)], [f291_nnf])).
cnf(c492, plain, ~'inj_on$'(X0,X1) | ~'member$a'(X2,X1) | 'fun_app$l'('inv_into$'(X1,X0),'fun_app$c'(X0,X2)) = tag_sort1(X2), inference(cnf_transformation, [status(esa)], [f291_sk])).
fof(f55, axiom, 'inj_on$'('f$','top$'), file('input', axiom55)).
fof(f55_nnf, plain, 'inj_on$'('f$','top$'), inference(nnf_transformation, [status(thm)], [f55])).
cnf(c56, plain, 'inj_on$'('f$','top$'), inference(cnf_transformation, [status(esa)], [f55_nnf])).
cnf(p3558, plain, ~'member$a'(X0,'top$') | 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$c'('f$',X0)) = tag_sort1(X0), inference(resolution, [status(thm)], [c492, c56])).
cnf(p3559, plain, 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$c'('f$',X0)) = tag_sort1(X0), inference(resolution, [status(thm)], [c67, p3558])).
cnf(c198, plain, ~'member$'(X0,'image$'(X1,X2)) | tag_sort1(sk24(X0,X1,X2)) = sk24(X0,X1,X2), inference(cnf_transformation, [status(esa)], [f125_sk])).
cnf(p1546, plain, tag_sort1(sk24('fun_app$c'(X0,X1),X0,'top$')) = sk24('fun_app$c'(X0,X1),X0,'top$'), inference(resolution, [status(thm)], [c198, c276])).
cnf(p41762_f0, plain, 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$c'('f$',X0)) = tag_sort1(sk24('fun_app$c'('f$',X0),'f$','top$')), inference(superposition, [status(thm)], [p1554, p3559])).
cnf(p41762_f1, plain, 'fun_app$l'('inv_into$'('top$','f$'),'fun_app$c'('f$',X0)) = sk24('fun_app$c'('f$',X0),'f$','top$'), inference(demodulation, [status(thm)], [p41762_f0, p1546])).
cnf(p41762, plain, tag_sort1(X0) = sk24('fun_app$c'('f$',X0),'f$','top$'), inference(demodulation, [status(thm)], [p41762_f1, p3559])).
cnf(p41811_f0, plain, tag_sort1('fun_app$d'('i$',X0)) = sk24('fun_app$b'('g$',X0),'f$','top$'), inference(superposition, [status(thm)], [p4389, p41762])).
cnf(p41811, plain, 'fun_app$d'('i$',X0) = sk24('fun_app$b'('g$',X0),'f$','top$'), inference(demodulation, [status(thm)], [p41811_f0, c1037])).
cnf(p431528_f0, plain, 'fun_app$c'('comp$k'('g$','j$'),'fun_app$d'('i$',X0)) = 'fun_app$c'('f$',sk24('fun_app$b'(tag_sort12('g$'),X0),'f$','top$')), inference(superposition, [status(thm)], [p431296, p5678])).
cnf(p431528_f1, plain, 'fun_app$c'('comp$k'('g$','j$'),'fun_app$d'('i$',X0)) = 'fun_app$c'('f$',sk24('fun_app$b'('g$',X0),'f$','top$')), inference(demodulation, [status(thm)], [p431528_f0, c1094])).
cnf(p431528_f2, plain, 'fun_app$c'('comp$k'('g$','j$'),'fun_app$d'('i$',X0)) = 'fun_app$c'('f$','fun_app$d'('i$',X0)), inference(demodulation, [status(thm)], [p431528_f1, p41811])).
cnf(p431528, plain, 'fun_app$c'('comp$k'('g$','j$'),'fun_app$d'('i$',X0)) = 'fun_app$b'('g$',X0), inference(demodulation, [status(thm)], [p431528_f2, p4389])).
fof(f385, axiom, (! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3] : (('image$e'(A__questionmark_v0,A__questionmark_v1) = 'top$' & (! [A__questionmark_v4] : ((tag_sort2(A__questionmark_v4) = A__questionmark_v4) => ('member$b'(A__questionmark_v4,A__questionmark_v1) => 'fun_app$b'('fun_app$a'('comp$'(A__questionmark_v2),A__questionmark_v0),A__questionmark_v4) = 'fun_app$b'('fun_app$a'('comp$'(A__questionmark_v3),A__questionmark_v0),A__questionmark_v4))))) => tag_sort10(A__questionmark_v2) = tag_sort10(A__questionmark_v3))), file('input', axiom385)).
fof(f385_nnf, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3] : ((('image$e'(A__questionmark_v0,A__questionmark_v1) != 'top$' | ? [A__questionmark_v4] : ((tag_sort2(A__questionmark_v4) = A__questionmark_v4 & ('member$b'(A__questionmark_v4,A__questionmark_v1) & 'fun_app$b'('fun_app$a'('comp$'(A__questionmark_v2),A__questionmark_v0),A__questionmark_v4) != 'fun_app$b'('fun_app$a'('comp$'(A__questionmark_v3),A__questionmark_v0),A__questionmark_v4))))) | tag_sort10(A__questionmark_v2) = tag_sort10(A__questionmark_v3))), inference(nnf_transformation, [status(thm)], [f385])).
fof(f385_sk, plain, ! [A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3] : ((('image$e'(A__questionmark_v0,A__questionmark_v1) != 'top$' | (tag_sort2(sk112(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3)) = sk112(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3) & ('member$b'(sk112(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3),A__questionmark_v1) & 'fun_app$b'('fun_app$a'('comp$'(A__questionmark_v2),A__questionmark_v0),sk112(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3)) != 'fun_app$b'('fun_app$a'('comp$'(A__questionmark_v3),A__questionmark_v0),sk112(A__questionmark_v0,A__questionmark_v1,A__questionmark_v2,A__questionmark_v3))))) | tag_sort10(A__questionmark_v2) = tag_sort10(A__questionmark_v3))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk112])], [f385_nnf])).
cnf(c620, plain, 'image$e'(X0,X1) != 'top$' | tag_sort10(X2) = tag_sort10(X3) | 'fun_app$b'('fun_app$a'('comp$'(X2),X0),sk112(X0,X1,X2,X3)) != 'fun_app$b'('fun_app$a'('comp$'(X3),X0),sk112(X0,X1,X2,X3)), inference(cnf_transformation, [status(esa)], [f385_sk])).
cnf(p5343, plain, 'image$e'(X0,X1) != 'top$' | tag_sort10(X2) = tag_sort10(X3) | 'fun_app$c'(X2,'fun_app$d'(X0,sk112(X0,X1,X2,X3))) != 'fun_app$c'(X3,'fun_app$d'(X0,sk112(X0,X1,X2,X3))), inference(demodulation, [status(thm)], [c6, c620])).
fof(f686, axiom, tag_sort10('f$') = 'f$', introduced(definition, [new_symbols(definition, [tag_sort10])])).
fof(f686_nnf, plain, tag_sort10('f$') = 'f$', inference(nnf_transformation, [status(thm)], [f686])).
cnf(c1083, plain, tag_sort10('f$') = 'f$', inference(cnf_transformation, [status(esa)], [f686_nnf])).
cnf(p5376_f0, plain, 'image$e'('i$',X0) != 'top$' | tag_sort10('f$') = tag_sort10(X1) | 'fun_app$b'('g$',sk112('i$',X0,'f$',X1)) != 'fun_app$c'(X1,'fun_app$d'('i$',sk112('i$',X0,'f$',X1))), inference(superposition, [status(thm)], [p4389, p5343])).
cnf(p5376, plain, 'image$e'('i$',X0) != 'top$' | 'f$' = tag_sort10(X1) | 'fun_app$b'('g$',sk112('i$',X0,'f$',X1)) != 'fun_app$c'(X1,'fun_app$d'('i$',sk112('i$',X0,'f$',X1))), inference(demodulation, [status(thm)], [p5376_f0, c1083])).
fof(f688, axiom, ! [X1,X2] : tag_sort10('comp$k'(X1,X2)) = 'comp$k'(X1,X2), introduced(definition, [new_symbols(definition, [tag_sort10])])).
fof(f688_nnf, plain, ! [X1,X2] : (tag_sort10('comp$k'(X1,X2)) = 'comp$k'(X1,X2)), inference(nnf_transformation, [status(thm)], [f688])).
fof(f688_sk, plain, ! [X1,X2] : (tag_sort10('comp$k'(X1,X2)) = 'comp$k'(X1,X2)), inference(skolemisation, [status(esa)], [f688_nnf])).
cnf(c1085, plain, tag_sort10('comp$k'(X0,X1)) = 'comp$k'(X0,X1), inference(cnf_transformation, [status(esa)], [f688_sk])).
cnf(p478640_f0, plain, 'image$e'('i$',X0) != 'top$' | 'f$' = tag_sort10('comp$k'('g$','j$')) | 'fun_app$b'('g$',sk112('i$',X0,'f$','comp$k'('g$','j$'))) != 'fun_app$b'('g$',sk112('i$',X0,'f$','comp$k'('g$','j$'))), inference(superposition, [status(thm)], [p431528, p5376])).
cnf(p478640, plain, 'image$e'('i$',X0) != 'top$' | 'f$' = 'comp$k'('g$','j$') | 'fun_app$b'('g$',sk112('i$',X0,'f$','comp$k'('g$','j$'))) != 'fun_app$b'('g$',sk112('i$',X0,'f$','comp$k'('g$','j$'))), inference(demodulation, [status(thm)], [p478640_f0, c1085])).
cnf(p478641, plain, 'image$e'('i$',X0) != 'top$' | 'f$' = 'comp$k'('g$','j$'), inference(equality_resolution, [status(thm)], [p478640])).
cnf(ssp45, plain, (spl75 | spl76), inference(avatar_split_clause, [status(thm)], [p478641, sdef75, sdef76])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp45, sct14, sct15])).
% SZS output end Proof for input
% SZS output end Proof for input
