% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(f9, axiom, (bG9 <=> ((bG8 & f0(tt)) | (~ (bG8) & f0(ff)))), introduced(definition, [new_symbols(definition, [bG9])])).
fof(f9_nnf, plain, ((~(bG9) | ((bG8 & f0(tt)) | (~(bG8) & f0(ff)))) & (bG9 | ((~(bG8) | ~(f0(tt))) & (bG8 | ~(f0(ff)))))), inference(nnf_transformation, [status(thm)], [f9])).
fof(f9_sk, plain, ((~(bG9) | ((bG8 & f0(tt)) | (~(bG8) & f0(ff)))) & (bG9 | ((~(bG8) | ~(f0(tt))) & (bG8 | ~(f0(ff)))))), inference(skolemisation, [status(esa)], [f9_nnf])).
cnf(c55, plain, ~bG9 | bG8 | f0(ff), inference(cnf_transformation, [status(esa)], [f9_sk])).
fof(f10, conjecture, (((bG3 & f0(tt)) | (~ (bG3) & f0(ff))) <=> ((bG9 & f0(tt)) | (~ (bG9) & f0(ff)))), file('input', kaminski3)).
fof(f10_neg, negated_conjecture, ~((((bG3 & f0(tt)) | (~ (bG3) & f0(ff))) <=> ((bG9 & f0(tt)) | (~ (bG9) & f0(ff))))), inference(negated_conjecture, [status(cth)], [f10])).
fof(f10_nnf, plain, ((((bG3 & f0(tt)) | (~(bG3) & f0(ff))) & ((~(bG9) | ~(f0(tt))) & (bG9 | ~(f0(ff))))) | (((~(bG3) | ~(f0(tt))) & (bG3 | ~(f0(ff)))) & ((bG9 & f0(tt)) | (~(bG9) & f0(ff))))), inference(nnf_transformation, [status(thm)], [f10_neg])).
fof(f10_sk, plain, ((((bG3 & f0(tt)) | (~(bG3) & f0(ff))) & ((~(bG9) | ~(f0(tt))) & (bG9 | ~(f0(ff))))) | (((~(bG3) | ~(f0(tt))) & (bG3 | ~(f0(ff)))) & ((bG9 & f0(tt)) | (~(bG9) & f0(ff))))), inference(skolemisation, [status(esa)], [f10_nnf])).
cnf(c71, plain, ~def0 | bG9 | ~f0(ff), inference(cnf_transformation, [status(esa), new_symbols(definition, [def0])], [f10_sk])).
cnf(c63, plain, def0 | bG9 | f0(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(c61, plain, def0 | bG3 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p61, plain, def0 | bG9 | bG3, inference(resolution, [status(thm)], [c63, c61])).
cnf(p63, plain, bG9 | ~f0(ff) | bG3, inference(resolution, [status(thm)], [c71, p61])).
cnf(c67, plain, ~def0 | bG3 | f0(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p62, plain, bG3 | f0(ff) | bG9, inference(resolution, [status(thm)], [c67, p61])).
cnf(p64, plain, bG9 | bG3, inference(resolution, [status(thm)], [p63, p62])).
cnf(p70, plain, bG8 | f0(ff) | bG3, inference(resolution, [status(thm)], [c55, p64])).
fof(f8, axiom, (bG8 <=> ((bG7 & f0(tt)) | (~ (bG7) & f0(ff)))), introduced(definition, [new_symbols(definition, [bG8])])).
fof(f8_nnf, plain, ((~(bG8) | ((bG7 & f0(tt)) | (~(bG7) & f0(ff)))) & (bG8 | ((~(bG7) | ~(f0(tt))) & (bG7 | ~(f0(ff)))))), inference(nnf_transformation, [status(thm)], [f8])).
fof(f8_sk, plain, ((~(bG8) | ((bG7 & f0(tt)) | (~(bG7) & f0(ff)))) & (bG8 | ((~(bG7) | ~(f0(tt))) & (bG7 | ~(f0(ff)))))), inference(skolemisation, [status(esa)], [f8_nnf])).
cnf(c53, plain, bG8 | bG7 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(p72, plain, bG8 | bG3 | bG7, inference(resolution, [status(thm)], [p70, c53])).
cnf(c49, plain, ~bG8 | bG7 | f0(ff), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(p74, plain, bG3 | bG7 | f0(ff), inference(resolution, [status(thm)], [p72, c49])).
cnf(p75, plain, bG3 | bG7 | def0, inference(resolution, [status(thm)], [p74, c61])).
cnf(c70, plain, ~def0 | ~bG9 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p77, plain, bG3 | bG7 | ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p75, c70])).
cnf(p81, plain, bG3 | bG7 | ~f0(tt), inference(resolution, [status(thm)], [p77, p64])).
cnf(c56, plain, ~bG9 | f0(tt) | ~bG8, inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(p76, plain, f0(tt) | ~bG8 | bG3, inference(resolution, [status(thm)], [c56, p64])).
cnf(p78, plain, f0(tt) | bG3 | bG7, inference(resolution, [status(thm)], [p76, p72])).
cnf(p82, plain, bG3 | bG7, inference(resolution, [status(thm)], [p81, p78])).
fof(f7, axiom, (bG7 <=> ((bG6 & f1(tt)) | (~ (bG6) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG7])])).
fof(f7_nnf, plain, ((~(bG7) | ((bG6 & f1(tt)) | (~(bG6) & f1(ff)))) & (bG7 | ((~(bG6) | ~(f1(tt))) & (bG6 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f7])).
fof(f7_sk, plain, ((~(bG7) | ((bG6 & f1(tt)) | (~(bG6) & f1(ff)))) & (bG7 | ((~(bG6) | ~(f1(tt))) & (bG6 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f7_nnf])).
cnf(c43, plain, ~bG7 | bG6 | f1(ff), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(p83, plain, bG3 | bG6 | f1(ff), inference(resolution, [status(thm)], [p82, c43])).
fof(f3, axiom, (bG3 <=> ((bG2 & f1(tt)) | (~ (bG2) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG3])])).
fof(f3_nnf, plain, ((~(bG3) | ((bG2 & f1(tt)) | (~(bG2) & f1(ff)))) & (bG3 | ((~(bG2) | ~(f1(tt))) & (bG2 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f3])).
fof(f3_sk, plain, ((~(bG3) | ((bG2 & f1(tt)) | (~(bG2) & f1(ff)))) & (bG3 | ((~(bG2) | ~(f1(tt))) & (bG2 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f3_nnf])).
cnf(c23, plain, bG3 | bG2 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(p88, plain, bG3 | bG6 | bG2, inference(resolution, [status(thm)], [p83, c23])).
fof(f6, axiom, (bG6 <=> ((bG5 & f2(tt)) | (~ (bG5) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG6])])).
fof(f6_nnf, plain, ((~(bG6) | ((bG5 & f2(tt)) | (~(bG5) & f2(ff)))) & (bG6 | ((~(bG5) | ~(f2(tt))) & (bG5 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f6])).
fof(f6_sk, plain, ((~(bG6) | ((bG5 & f2(tt)) | (~(bG5) & f2(ff)))) & (bG6 | ((~(bG5) | ~(f2(tt))) & (bG5 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f6_nnf])).
cnf(c37, plain, ~bG6 | bG5 | f2(ff), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(p89, plain, bG3 | bG2 | bG5 | f2(ff), inference(resolution, [status(thm)], [p88, c37])).
fof(f5, axiom, (bG5 <=> ((bG4 & f2(tt)) | (~ (bG4) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG5])])).
fof(f5_nnf, plain, ((~(bG5) | ((bG4 & f2(tt)) | (~(bG4) & f2(ff)))) & (bG5 | ((~(bG4) | ~(f2(tt))) & (bG4 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ((~(bG5) | ((bG4 & f2(tt)) | (~(bG4) & f2(ff)))) & (bG5 | ((~(bG4) | ~(f2(tt))) & (bG4 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c35, plain, bG5 | bG4 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p102, plain, bG3 | bG2 | bG5 | bG4, inference(resolution, [status(thm)], [p89, c35])).
cnf(c31, plain, ~bG5 | bG4 | f2(ff), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p103, plain, bG3 | bG2 | bG4 | f2(ff), inference(resolution, [status(thm)], [p102, c31])).
fof(f4, axiom, (bG4 <=> ((x & f2(tt)) | (~ (x) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG4])])).
fof(f4_nnf, plain, ((~(bG4) | ((x & f2(tt)) | (~(x) & f2(ff)))) & (bG4 | ((~(x) | ~(f2(tt))) & (x | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f4])).
fof(f4_sk, plain, ((~(bG4) | ((x & f2(tt)) | (~(x) & f2(ff)))) & (bG4 | ((~(x) | ~(f2(tt))) & (x | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f4_nnf])).
cnf(c29, plain, bG4 | x | ~f2(ff), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p107, plain, bG3 | bG2 | bG4 | x, inference(resolution, [status(thm)], [p103, c29])).
cnf(c25, plain, ~bG4 | x | f2(ff), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p108, plain, bG3 | bG2 | x | f2(ff), inference(resolution, [status(thm)], [p107, c25])).
fof(f0, axiom, (bG0 <=> ((x & f2(tt)) | (~ (x) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG0])])).
fof(f0_nnf, plain, ((~(bG0) | ((x & f2(tt)) | (~(x) & f2(ff)))) & (bG0 | ((~(x) | ~(f2(tt))) & (x | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ((~(bG0) | ((x & f2(tt)) | (~(x) & f2(ff)))) & (bG0 | ((~(x) | ~(f2(tt))) & (x | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c5, plain, bG0 | x | ~f2(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p110, plain, bG3 | bG2 | x | bG0, inference(resolution, [status(thm)], [p108, c5])).
cnf(c19, plain, ~bG3 | bG2 | f1(ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(p114, plain, bG2 | x | bG0 | f1(ff), inference(resolution, [status(thm)], [p110, c19])).
fof(f1, axiom, (bG1 <=> ((bG0 & f1(tt)) | (~ (bG0) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG1])])).
fof(f1_nnf, plain, ((~(bG1) | ((bG0 & f1(tt)) | (~(bG0) & f1(ff)))) & (bG1 | ((~(bG0) | ~(f1(tt))) & (bG0 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ((~(bG1) | ((bG0 & f1(tt)) | (~(bG0) & f1(ff)))) & (bG1 | ((~(bG0) | ~(f1(tt))) & (bG0 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c11, plain, bG1 | bG0 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p115, plain, bG2 | x | bG0 | bG1, inference(resolution, [status(thm)], [p114, c11])).
fof(f2, axiom, (bG2 <=> ((bG1 & f1(tt)) | (~ (bG1) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG2])])).
fof(f2_nnf, plain, ((~(bG2) | ((bG1 & f1(tt)) | (~(bG1) & f1(ff)))) & (bG2 | ((~(bG1) | ~(f1(tt))) & (bG1 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ((~(bG2) | ((bG1 & f1(tt)) | (~(bG1) & f1(ff)))) & (bG2 | ((~(bG1) | ~(f1(tt))) & (bG1 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c13, plain, ~bG2 | bG1 | f1(ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p117, plain, x | bG0 | bG1 | f1(ff), inference(resolution, [status(thm)], [p115, c13])).
cnf(p121, plain, x | bG0 | bG1, inference(resolution, [status(thm)], [p117, c11])).
cnf(c7, plain, ~bG1 | bG0 | f1(ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p122, plain, x | bG0 | f1(ff), inference(resolution, [status(thm)], [p121, c7])).
cnf(c47, plain, bG7 | bG6 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(p124, plain, x | bG0 | bG7 | bG6, inference(resolution, [status(thm)], [p122, c47])).
cnf(c52, plain, bG8 | ~bG7 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(p125, plain, x | bG0 | bG6 | bG8 | ~f0(tt), inference(resolution, [status(thm)], [p124, c52])).
cnf(c59, plain, bG9 | bG8 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(p93, plain, bG9 | bG8 | def0, inference(resolution, [status(thm)], [c59, c63])).
cnf(c69, plain, ~def0 | f0(tt) | f0(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p95, plain, bG9 | bG8 | f0(tt) | f0(ff), inference(resolution, [status(thm)], [p93, c69])).
cnf(p112, plain, bG9 | bG8 | f0(tt), inference(resolution, [status(thm)], [p95, c59])).
cnf(p129, plain, x | bG0 | bG6 | bG8 | bG9, inference(resolution, [status(thm)], [p125, p112])).
cnf(c64, plain, def0 | f0(tt) | ~bG9, inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p130, plain, x | bG0 | bG6 | bG8 | def0 | f0(tt), inference(resolution, [status(thm)], [p129, c64])).
cnf(p136, plain, x | bG0 | bG6 | bG8 | def0, inference(resolution, [status(thm)], [p130, p125])).
cnf(c68, plain, ~def0 | f0(tt) | ~bG3, inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p137, plain, x | bG0 | bG6 | bG8 | f0(tt) | ~bG3, inference(resolution, [status(thm)], [p136, c68])).
cnf(p138, plain, x | bG0 | bG6 | bG8 | f0(tt) | bG2, inference(resolution, [status(thm)], [p137, p110])).
cnf(p140, plain, x | bG0 | bG6 | bG8 | bG2, inference(resolution, [status(thm)], [p138, p125])).
cnf(c50, plain, ~bG8 | f0(tt) | ~bG7, inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(p141, plain, x | bG0 | bG6 | bG2 | f0(tt) | ~bG7, inference(resolution, [status(thm)], [p140, c50])).
cnf(p144, plain, x | bG0 | bG6 | bG2 | f0(tt), inference(resolution, [status(thm)], [p141, p124])).
cnf(c60, plain, def0 | ~bG3 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p113, plain, bG2 | x | bG0 | def0 | ~f0(tt), inference(resolution, [status(thm)], [p110, c60])).
cnf(p145, plain, x | bG0 | bG6 | bG2 | def0, inference(resolution, [status(thm)], [p144, p113])).
cnf(p146, plain, x | bG0 | bG6 | bG2 | ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p145, c70])).
cnf(c58, plain, bG9 | ~bG8 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(p143, plain, x | bG0 | bG6 | bG2 | bG9 | ~f0(tt), inference(resolution, [status(thm)], [p140, c58])).
cnf(p148, plain, x | bG0 | bG6 | bG2 | bG9, inference(resolution, [status(thm)], [p143, p144])).
cnf(p149, plain, x | bG0 | bG6 | bG2 | ~f0(tt), inference(resolution, [status(thm)], [p146, p148])).
cnf(p150, plain, x | bG0 | bG6 | bG2, inference(resolution, [status(thm)], [p149, p144])).
cnf(p151, plain, x | bG0 | bG2 | bG5 | f2(ff), inference(resolution, [status(thm)], [p150, c37])).
cnf(p154, plain, x | bG0 | bG2 | bG5, inference(resolution, [status(thm)], [p151, c5])).
cnf(p155, plain, x | bG0 | bG2 | bG4 | f2(ff), inference(resolution, [status(thm)], [p154, c31])).
cnf(p158, plain, x | bG0 | bG2 | bG4, inference(resolution, [status(thm)], [p155, c5])).
cnf(p159, plain, x | bG0 | bG2 | f2(ff), inference(resolution, [status(thm)], [p158, c25])).
cnf(p160, plain, x | bG0 | bG2, inference(resolution, [status(thm)], [p159, c5])).
cnf(c22, plain, bG3 | ~bG2 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(p162, plain, x | bG0 | bG3 | ~f1(tt), inference(resolution, [status(thm)], [p160, c22])).
cnf(c14, plain, ~bG2 | f1(tt) | ~bG1, inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p161, plain, x | bG0 | f1(tt) | ~bG1, inference(resolution, [status(thm)], [p160, c14])).
cnf(p163, plain, x | bG0 | f1(tt), inference(resolution, [status(thm)], [p161, p121])).
cnf(p164, plain, x | bG0 | bG3, inference(resolution, [status(thm)], [p162, p163])).
cnf(p166, plain, x | bG0 | bG6 | bG8 | f0(tt), inference(resolution, [status(thm)], [p164, p137])).
cnf(p171, plain, x | bG0 | bG6 | bG8, inference(resolution, [status(thm)], [p166, p125])).
cnf(p172, plain, x | bG0 | bG6 | f0(tt) | ~bG7, inference(resolution, [status(thm)], [p171, c50])).
cnf(p175, plain, x | bG0 | bG6 | f0(tt), inference(resolution, [status(thm)], [p172, p124])).
cnf(p165, plain, x | bG0 | def0 | ~f0(tt), inference(resolution, [status(thm)], [p164, c60])).
cnf(p177, plain, x | bG0 | bG6 | def0, inference(resolution, [status(thm)], [p175, p165])).
cnf(p178, plain, x | bG0 | bG6 | ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p177, c70])).
cnf(p174, plain, x | bG0 | bG6 | bG9 | ~f0(tt), inference(resolution, [status(thm)], [p171, c58])).
cnf(p180, plain, x | bG0 | bG6 | bG9, inference(resolution, [status(thm)], [p174, p175])).
cnf(p181, plain, x | bG0 | bG6 | ~f0(tt), inference(resolution, [status(thm)], [p178, p180])).
cnf(p182, plain, x | bG0 | bG6, inference(resolution, [status(thm)], [p181, p175])).
cnf(p183, plain, x | bG0 | bG5 | f2(ff), inference(resolution, [status(thm)], [p182, c37])).
cnf(p187, plain, x | bG0 | bG5, inference(resolution, [status(thm)], [p183, c5])).
cnf(p188, plain, x | bG0 | bG4 | f2(ff), inference(resolution, [status(thm)], [p187, c31])).
cnf(p192, plain, x | bG0 | bG4, inference(resolution, [status(thm)], [p188, c5])).
cnf(p194, plain, x | bG0 | f2(ff), inference(resolution, [status(thm)], [p192, c25])).
cnf(p195, plain, x | bG0, inference(resolution, [status(thm)], [p194, c5])).
cnf(c4, plain, bG0 | ~x | ~f2(tt), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p196, plain, bG0 | ~f2(tt), inference(resolution, [status(thm)], [p195, c4])).
cnf(c38, plain, ~bG6 | f2(tt) | ~bG5, inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(p90, plain, bG3 | bG2 | f2(tt) | ~bG5, inference(resolution, [status(thm)], [p88, c38])).
cnf(p104, plain, bG3 | bG2 | f2(tt) | bG4, inference(resolution, [status(thm)], [p90, p102])).
cnf(p197, plain, bG0 | bG3 | bG2 | bG4, inference(resolution, [status(thm)], [p196, p104])).
cnf(c26, plain, ~bG4 | f2(tt) | ~x, inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p199, plain, bG0 | bG3 | bG2 | f2(tt) | ~x, inference(resolution, [status(thm)], [p197, c26])).
cnf(p201, plain, bG0 | bG3 | bG2 | f2(tt), inference(resolution, [status(thm)], [p199, p195])).
cnf(p202, plain, bG0 | bG3 | bG2, inference(resolution, [status(thm)], [p201, p196])).
cnf(p205, plain, bG0 | bG2 | f1(ff), inference(resolution, [status(thm)], [p202, c19])).
cnf(p206, plain, bG0 | bG2 | bG1, inference(resolution, [status(thm)], [p205, c11])).
cnf(p208, plain, bG0 | bG1 | f1(ff), inference(resolution, [status(thm)], [p206, c13])).
cnf(p210, plain, bG0 | bG1, inference(resolution, [status(thm)], [p208, c11])).
cnf(p212, plain, bG0 | f1(ff), inference(resolution, [status(thm)], [p210, c7])).
cnf(p214, plain, bG0 | bG7 | bG6, inference(resolution, [status(thm)], [p212, c47])).
cnf(p215, plain, bG0 | bG6 | bG8 | ~f0(tt), inference(resolution, [status(thm)], [p214, c52])).
cnf(p219, plain, bG0 | bG6 | bG8 | bG9, inference(resolution, [status(thm)], [p215, p112])).
cnf(p220, plain, bG0 | bG6 | bG8 | def0 | f0(tt), inference(resolution, [status(thm)], [p219, c64])).
cnf(p223, plain, bG0 | bG6 | bG8 | def0, inference(resolution, [status(thm)], [p220, p215])).
cnf(p225, plain, bG0 | bG6 | bG8 | f0(tt) | ~bG3, inference(resolution, [status(thm)], [p223, c68])).
cnf(p226, plain, bG0 | bG6 | bG8 | f0(tt) | bG2, inference(resolution, [status(thm)], [p225, p202])).
cnf(p227, plain, bG0 | bG6 | bG8 | bG2, inference(resolution, [status(thm)], [p226, p215])).
cnf(p228, plain, bG0 | bG6 | bG2 | f0(tt) | ~bG7, inference(resolution, [status(thm)], [p227, c50])).
cnf(p231, plain, bG0 | bG6 | bG2 | f0(tt), inference(resolution, [status(thm)], [p228, p214])).
cnf(p204, plain, bG0 | bG2 | def0 | ~f0(tt), inference(resolution, [status(thm)], [p202, c60])).
cnf(p232, plain, bG0 | bG6 | bG2 | def0, inference(resolution, [status(thm)], [p231, p204])).
cnf(p233, plain, bG0 | bG6 | bG2 | ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p232, c70])).
cnf(p230, plain, bG0 | bG6 | bG2 | bG9 | ~f0(tt), inference(resolution, [status(thm)], [p227, c58])).
cnf(p235, plain, bG0 | bG6 | bG2 | bG9, inference(resolution, [status(thm)], [p230, p231])).
cnf(p236, plain, bG0 | bG6 | bG2 | ~f0(tt), inference(resolution, [status(thm)], [p233, p235])).
cnf(p237, plain, bG0 | bG6 | bG2, inference(resolution, [status(thm)], [p236, p231])).
cnf(p239, plain, bG0 | bG2 | f2(tt) | ~bG5, inference(resolution, [status(thm)], [p237, c38])).
cnf(p238, plain, bG0 | bG2 | bG5 | f2(ff), inference(resolution, [status(thm)], [p237, c37])).
cnf(p241, plain, bG0 | bG2 | bG5 | bG4, inference(resolution, [status(thm)], [p238, c35])).
cnf(p243, plain, bG0 | bG2 | f2(tt) | bG4, inference(resolution, [status(thm)], [p239, p241])).
cnf(p244, plain, bG0 | bG2 | bG4, inference(resolution, [status(thm)], [p243, p196])).
cnf(p245, plain, bG0 | bG2 | f2(tt) | ~x, inference(resolution, [status(thm)], [p244, c26])).
cnf(p246, plain, bG0 | bG2 | f2(tt), inference(resolution, [status(thm)], [p245, p195])).
cnf(p247, plain, bG0 | bG2, inference(resolution, [status(thm)], [p246, p196])).
cnf(p249, plain, bG0 | bG3 | ~f1(tt), inference(resolution, [status(thm)], [p247, c22])).
cnf(p248, plain, bG0 | f1(tt) | ~bG1, inference(resolution, [status(thm)], [p247, c14])).
cnf(p250, plain, bG0 | f1(tt), inference(resolution, [status(thm)], [p248, p210])).
cnf(p251, plain, bG0 | bG3, inference(resolution, [status(thm)], [p249, p250])).
cnf(p253, plain, bG0 | bG6 | bG8 | f0(tt), inference(resolution, [status(thm)], [p251, p225])).
cnf(p255, plain, bG0 | bG6 | bG8, inference(resolution, [status(thm)], [p253, p215])).
cnf(p256, plain, bG0 | bG6 | f0(tt) | ~bG7, inference(resolution, [status(thm)], [p255, c50])).
cnf(p262, plain, bG0 | bG6 | f0(tt), inference(resolution, [status(thm)], [p256, p214])).
cnf(p252, plain, bG0 | def0 | ~f0(tt), inference(resolution, [status(thm)], [p251, c60])).
cnf(p263, plain, bG0 | bG6 | def0, inference(resolution, [status(thm)], [p262, p252])).
cnf(p265, plain, bG0 | bG6 | ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p263, c70])).
cnf(p258, plain, bG0 | bG6 | bG9 | ~f0(tt), inference(resolution, [status(thm)], [p255, c58])).
cnf(p264, plain, bG0 | bG6 | bG9, inference(resolution, [status(thm)], [p258, p262])).
cnf(p266, plain, bG0 | bG6 | ~f0(tt), inference(resolution, [status(thm)], [p265, p264])).
cnf(p267, plain, bG0 | bG6, inference(resolution, [status(thm)], [p266, p262])).
cnf(p270, plain, bG0 | f2(tt) | ~bG5, inference(resolution, [status(thm)], [p267, c38])).
cnf(p269, plain, bG0 | bG5 | f2(ff), inference(resolution, [status(thm)], [p267, c37])).
cnf(p273, plain, bG0 | bG5 | bG4, inference(resolution, [status(thm)], [p269, c35])).
cnf(p275, plain, bG0 | f2(tt) | bG4, inference(resolution, [status(thm)], [p270, p273])).
cnf(p278, plain, bG0 | bG4, inference(resolution, [status(thm)], [p275, p196])).
cnf(p279, plain, bG0 | f2(tt) | ~x, inference(resolution, [status(thm)], [p278, c26])).
cnf(p283, plain, bG0 | f2(tt), inference(resolution, [status(thm)], [p279, p195])).
cnf(p285, plain, bG0, inference(resolution, [status(thm)], [p283, p196])).
cnf(c1, plain, ~bG0 | x | f2(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p286, plain, x | f2(ff), inference(resolution, [status(thm)], [p285, c1])).
cnf(c41, plain, bG6 | bG5 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(p291, plain, x | bG6 | bG5, inference(resolution, [status(thm)], [p286, c41])).
cnf(c44, plain, ~bG7 | f1(tt) | ~bG6, inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(p84, plain, bG3 | f1(tt) | ~bG6, inference(resolution, [status(thm)], [p82, c44])).
cnf(p297, plain, x | bG5 | bG3 | f1(tt), inference(resolution, [status(thm)], [p291, p84])).
cnf(c10, plain, bG1 | ~bG0 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p289, plain, bG1 | ~f1(tt), inference(resolution, [status(thm)], [p285, c10])).
cnf(p304, plain, x | bG5 | bG3 | bG1, inference(resolution, [status(thm)], [p297, p289])).
cnf(c40, plain, bG6 | ~bG5 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(p306, plain, x | bG3 | bG1 | bG6 | ~f2(tt), inference(resolution, [status(thm)], [p304, c40])).
cnf(c32, plain, ~bG5 | f2(tt) | ~bG4, inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p305, plain, x | bG3 | bG1 | f2(tt) | ~bG4, inference(resolution, [status(thm)], [p304, c32])).
cnf(p290, plain, x | bG4, inference(resolution, [status(thm)], [p286, c29])).
cnf(p310, plain, x | bG3 | bG1 | f2(tt), inference(resolution, [status(thm)], [p305, p290])).
cnf(p311, plain, x | bG3 | bG1 | bG6, inference(resolution, [status(thm)], [p306, p310])).
cnf(p312, plain, x | bG3 | bG1 | f1(tt), inference(resolution, [status(thm)], [p311, p84])).
cnf(p313, plain, x | bG3 | bG1, inference(resolution, [status(thm)], [p312, p289])).
cnf(c20, plain, ~bG3 | f1(tt) | ~bG2, inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(p315, plain, x | bG1 | f1(tt) | ~bG2, inference(resolution, [status(thm)], [p313, c20])).
cnf(p92, plain, bG3 | f1(tt) | bG2, inference(resolution, [status(thm)], [p84, p88])).
cnf(p293, plain, bG1 | bG3 | bG2, inference(resolution, [status(thm)], [p289, p92])).
cnf(p299, plain, bG1 | bG2 | f1(ff), inference(resolution, [status(thm)], [p293, c19])).
cnf(c17, plain, bG2 | bG1 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p300, plain, bG1 | bG2, inference(resolution, [status(thm)], [p299, c17])).
cnf(p319, plain, x | bG1 | f1(tt), inference(resolution, [status(thm)], [p315, p300])).
cnf(p320, plain, x | bG1, inference(resolution, [status(thm)], [p319, p289])).
cnf(c8, plain, ~bG1 | f1(tt) | ~bG0, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p321, plain, x | f1(tt) | ~bG0, inference(resolution, [status(thm)], [p320, c8])).
cnf(p324, plain, x | f1(tt), inference(resolution, [status(thm)], [p321, p285])).
cnf(c46, plain, bG7 | ~bG6 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(p296, plain, x | bG5 | bG7 | ~f1(tt), inference(resolution, [status(thm)], [p291, c46])).
cnf(p325, plain, x | bG5 | bG7, inference(resolution, [status(thm)], [p324, p296])).
cnf(p326, plain, x | bG5 | bG8 | ~f0(tt), inference(resolution, [status(thm)], [p325, c52])).
cnf(p329, plain, x | bG5 | bG8 | bG9, inference(resolution, [status(thm)], [p326, p112])).
cnf(p334, plain, x | bG5 | bG8 | def0 | f0(tt), inference(resolution, [status(thm)], [p329, c64])).
cnf(p339, plain, x | bG5 | bG8 | def0, inference(resolution, [status(thm)], [p334, p326])).
cnf(p340, plain, x | bG5 | bG8 | f0(tt) | ~bG3, inference(resolution, [status(thm)], [p339, c68])).
cnf(c16, plain, bG2 | ~bG1 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p323, plain, x | bG2 | ~f1(tt), inference(resolution, [status(thm)], [p320, c16])).
cnf(p328, plain, x | bG2, inference(resolution, [status(thm)], [p323, p324])).
cnf(p330, plain, x | bG3 | ~f1(tt), inference(resolution, [status(thm)], [p328, c22])).
cnf(p331, plain, x | bG3, inference(resolution, [status(thm)], [p330, p324])).
cnf(p342, plain, x | bG5 | bG8 | f0(tt), inference(resolution, [status(thm)], [p340, p331])).
cnf(p343, plain, x | bG5 | bG8, inference(resolution, [status(thm)], [p342, p326])).
cnf(p346, plain, x | bG5 | bG9 | ~f0(tt), inference(resolution, [status(thm)], [p343, c58])).
cnf(p344, plain, x | bG5 | f0(tt) | ~bG7, inference(resolution, [status(thm)], [p343, c50])).
cnf(p347, plain, x | bG5 | f0(tt), inference(resolution, [status(thm)], [p344, p325])).
cnf(p351, plain, x | bG5 | bG9, inference(resolution, [status(thm)], [p346, p347])).
cnf(p332, plain, x | def0 | ~f0(tt), inference(resolution, [status(thm)], [p331, c60])).
cnf(p348, plain, x | bG5 | def0, inference(resolution, [status(thm)], [p347, p332])).
cnf(p349, plain, x | bG5 | ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p348, c70])).
cnf(p352, plain, x | bG5 | ~f0(tt), inference(resolution, [status(thm)], [p351, p349])).
cnf(p353, plain, x | bG5, inference(resolution, [status(thm)], [p352, p347])).
cnf(p354, plain, x | f2(tt) | ~bG4, inference(resolution, [status(thm)], [p353, c32])).
cnf(p356, plain, x | f2(tt), inference(resolution, [status(thm)], [p354, p290])).
cnf(p355, plain, x | bG6 | ~f2(tt), inference(resolution, [status(thm)], [p353, c40])).
cnf(p357, plain, x | bG6, inference(resolution, [status(thm)], [p356, p355])).
cnf(p358, plain, x | bG7 | ~f1(tt), inference(resolution, [status(thm)], [p357, c46])).
cnf(p359, plain, x | bG7, inference(resolution, [status(thm)], [p358, p324])).
cnf(p360, plain, x | bG8 | ~f0(tt), inference(resolution, [status(thm)], [p359, c52])).
cnf(p361, plain, x | bG8 | bG9, inference(resolution, [status(thm)], [p360, p112])).
cnf(p362, plain, x | bG8 | def0 | f0(tt), inference(resolution, [status(thm)], [p361, c64])).
cnf(p364, plain, x | bG8 | def0, inference(resolution, [status(thm)], [p362, p332])).
cnf(p365, plain, x | bG8 | f0(tt) | ~bG3, inference(resolution, [status(thm)], [p364, c68])).
cnf(p366, plain, x | bG8 | f0(tt), inference(resolution, [status(thm)], [p365, p331])).
cnf(p367, plain, x | bG8, inference(resolution, [status(thm)], [p366, p360])).
cnf(p368, plain, x | f0(tt) | ~bG7, inference(resolution, [status(thm)], [p367, c50])).
cnf(p371, plain, x | f0(tt), inference(resolution, [status(thm)], [p368, p359])).
cnf(p372, plain, x | def0, inference(resolution, [status(thm)], [p371, p332])).
cnf(p374, plain, x | ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p372, c70])).
cnf(p370, plain, x | bG9 | ~f0(tt), inference(resolution, [status(thm)], [p367, c58])).
cnf(p373, plain, x | bG9, inference(resolution, [status(thm)], [p370, p371])).
cnf(p375, plain, x | ~f0(tt), inference(resolution, [status(thm)], [p374, p373])).
cnf(p376, plain, x, inference(resolution, [status(thm)], [p375, p371])).
cnf(c28, plain, bG4 | ~x | ~f2(tt), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p377, plain, bG4 | ~f2(tt), inference(resolution, [status(thm)], [p376, c28])).
cnf(c2, plain, ~bG0 | f2(tt) | ~x, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p287, plain, f2(tt) | ~x, inference(resolution, [status(thm)], [p285, c2])).
cnf(p378, plain, f2(tt), inference(resolution, [status(thm)], [p376, p287])).
cnf(p379, plain, bG4, inference(resolution, [status(thm)], [p377, p378])).
cnf(c34, plain, bG5 | ~bG4 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p380, plain, bG5 | ~f2(tt), inference(resolution, [status(thm)], [p379, c34])).
cnf(p381, plain, bG5, inference(resolution, [status(thm)], [p380, p378])).
cnf(p382, plain, bG6 | ~f2(tt), inference(resolution, [status(thm)], [p381, c40])).
cnf(p383, plain, bG6, inference(resolution, [status(thm)], [p382, p378])).
cnf(p385, plain, bG3 | f1(tt), inference(resolution, [status(thm)], [p383, p84])).
cnf(p386, plain, bG3 | bG1, inference(resolution, [status(thm)], [p385, p289])).
cnf(p388, plain, bG1 | f1(tt) | ~bG2, inference(resolution, [status(thm)], [p386, c20])).
cnf(p390, plain, bG1 | f1(tt), inference(resolution, [status(thm)], [p388, p300])).
cnf(p391, plain, bG1, inference(resolution, [status(thm)], [p390, p289])).
cnf(p392, plain, f1(tt) | ~bG0, inference(resolution, [status(thm)], [p391, c8])).
cnf(p395, plain, f1(tt), inference(resolution, [status(thm)], [p392, p285])).
cnf(p384, plain, bG7 | ~f1(tt), inference(resolution, [status(thm)], [p383, c46])).
cnf(p396, plain, bG7, inference(resolution, [status(thm)], [p395, p384])).
cnf(p397, plain, bG8 | ~f0(tt), inference(resolution, [status(thm)], [p396, c52])).
cnf(p400, plain, bG8 | bG9, inference(resolution, [status(thm)], [p397, p112])).
cnf(p401, plain, bG8 | def0 | f0(tt), inference(resolution, [status(thm)], [p400, c64])).
cnf(p405, plain, bG8 | def0, inference(resolution, [status(thm)], [p401, p397])).
cnf(p406, plain, bG8 | f0(tt) | ~bG3, inference(resolution, [status(thm)], [p405, c68])).
cnf(p394, plain, bG2 | ~f1(tt), inference(resolution, [status(thm)], [p391, c16])).
cnf(p398, plain, bG2, inference(resolution, [status(thm)], [p394, p395])).
cnf(p399, plain, bG3 | ~f1(tt), inference(resolution, [status(thm)], [p398, c22])).
cnf(p403, plain, bG3, inference(resolution, [status(thm)], [p399, p395])).
cnf(p407, plain, bG8 | f0(tt), inference(resolution, [status(thm)], [p406, p403])).
cnf(p408, plain, bG8, inference(resolution, [status(thm)], [p407, p397])).
cnf(p411, plain, bG9 | ~f0(tt), inference(resolution, [status(thm)], [p408, c58])).
cnf(p409, plain, f0(tt) | ~bG7, inference(resolution, [status(thm)], [p408, c50])).
cnf(p412, plain, f0(tt), inference(resolution, [status(thm)], [p409, p396])).
cnf(p416, plain, bG9, inference(resolution, [status(thm)], [p411, p412])).
cnf(p404, plain, def0 | ~f0(tt), inference(resolution, [status(thm)], [p403, c60])).
cnf(p413, plain, def0, inference(resolution, [status(thm)], [p412, p404])).
cnf(p414, plain, ~bG9 | ~f0(tt), inference(resolution, [status(thm)], [p413, c70])).
cnf(p417, plain, ~f0(tt), inference(resolution, [status(thm)], [p416, p414])).
cnf(p418, plain, $false, inference(resolution, [status(thm)], [p417, p412])).
% SZS output end Proof for input
% SZS output end Proof for input
