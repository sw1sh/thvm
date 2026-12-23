% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(proof_guard_0,type,spl18:$o).
tff(proof_guard_2,type,spl1:$o).
tff(proof_guard_6,type,spl22:$o).
tff(proof_guard_8,type,spl2:$o).
tff(proof_guard_12,type,spl0:$o).
tff(proof_guard_43,type,spl52:$o).
tff(proof_guard_45,type,spl19:$o).
tff(proof_guard_49,type,spl56:$o).
tff(proof_guard_51,type,spl26:$o).
tff(proof_guard_55,type,spl61:$o).
tff(proof_guard_57,type,spl24:$o).
tff(proof_guard_61,type,spl65:$o).
tff(proof_guard_63,type,spl25:$o).
tff(proof_guard_71,type,spl34:$o).
tff(proof_guard_87,type,spl40:$o).
tff(proof_guard_91,type,spl23:$o).
tff(proof_guard_93,type,spl17:$o).
tff(proof_guard_110,type,spl35:$o).
tff(proof_guard_118,type,spl44:$o).
tff(proof_guard_122,type,spl101:$o).
tff(proof_guard_124,type,spl38:$o).
tff(proof_guard_128,type,spl102:$o).
tff(proof_guard_132,type,spl103:$o).
tff(proof_guard_134,type,spl43:$o).
tff(proof_guard_144,type,spl41:$o).
tff(proof_guard_148,type,spl21:$o).
tff(proof_guard_159,type,spl123:$o).
tff(proof_guard_161,type,spl36:$o).
tff(proof_guard_166,type,spl45:$o).
tff(proof_guard_178,type,spl3:$o).
tff(proof_guard_185,type,spl4:$o).
tff(proof_guard_186,type,spl5:$o).
tff(proof_guard_215,type,spl37:$o).
tff(proof_guard_226,type,spl29:$o).
tff(proof_guard_232,type,spl31:$o).
tff(proof_guard_260,type,spl16:$o).
tff(sdef18, definition, (spl18 <=> holography = entry_of(b)), introduced(definition, [new_symbols(naming, [spl18])], [avatar_definition])).
tff(p288, plain, (holography = entry_of(b) | ~ (spl18)), inference(avatar_component_clause, [status(thm)], [sdef18])).
tff(sdef1, definition, (spl1 <=> holography != entry_of(b)), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
tff(p40, plain, (holography != entry_of(b) | ~ (spl1)), inference(avatar_component_clause, [status(thm)], [sdef1])).
tff(p290, plain, (~ (spl1) | ~ (spl18)), inference(resolution, [status(thm)], [p288, p40])).
tff(sct0, plain, (~ (spl1) | ~ (spl18)), inference(avatar_contradiction_clause, [status(thm)], [p290])).
tff(sdef22, definition, (spl22 <=> laser_etching = entry_of(c)), introduced(definition, [new_symbols(naming, [spl22])], [avatar_definition])).
tff(p294, plain, (laser_etching = entry_of(c) | ~ (spl22)), inference(avatar_component_clause, [status(thm)], [sdef22])).
tff(sdef2, definition, (spl2 <=> laser_etching != entry_of(c)), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
tff(p41, plain, (laser_etching != entry_of(c) | ~ (spl2)), inference(avatar_component_clause, [status(thm)], [sdef2])).
tff(p296, plain, (~ (spl2) | ~ (spl22)), inference(resolution, [status(thm)], [p294, p41])).
tff(sct1, plain, (~ (spl2) | ~ (spl22)), inference(avatar_contradiction_clause, [status(thm)], [p296])).
tff(sdef0, definition, (spl0 <=> reconstituted_materials_sculpture != entry_of(a)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
tff(p39, plain, (reconstituted_materials_sculpture != entry_of(a) | ~ (spl0)), inference(avatar_component_clause, [status(thm)], [sdef0])).
tff(f28, axiom, (entry_of(b) != laser_etching & (! [X:knowheyan] : (entry_of(X) = laser_etching => (X != a & place_of(X) != second)))), file('input', laser_etching_info)).
tff(c36_pre, plain, (! [X0:knowheyan] : (entry_of(X0) != laser_etching | X0 != a)), inference(cnf_transformation, [status(thm)], [f28])).
tff(c36, plain, entry_of(a) != laser_etching, inference(equality_resolution_with_deletion, [status(thm)], [c36_pre])).
tff(f23, axiom, (place_of(a) != first & entry_of(a) != holography), file('input', a_info)).
tff(c24, plain, entry_of(a) != holography, inference(cnf_transformation, [status(thm)], [f23])).
tff(f25, axiom, (! [X:knowheyan] : (entry_of(X) = collage_painting => (X != a & (X != c & (place_of(X) != first & place_of(X) != second))))), file('input', collage_info)).
tff(c27_pre, plain, (! [X0:knowheyan] : (entry_of(X0) != collage_painting | X0 != a)), inference(cnf_transformation, [status(thm)], [f25])).
tff(c27, plain, entry_of(a) != collage_painting, inference(equality_resolution_with_deletion, [status(thm)], [c27_pre])).
tff(f19, axiom, (! [X:entry] : (X = collage_painting | (X = holography | (X = laser_etching | X = reconstituted_materials_sculpture)))), file('input', only_entries)).
tff(c19, plain, (! [X0:entry] : (X0 = collage_painting | (X0 = holography | (X0 = laser_etching | X0 = reconstituted_materials_sculpture)))), inference(cnf_transformation, [status(thm)], [f19])).
tff(f38, plain, (! [X1:knowheyan] : $true), introduced(tautology, [])).
tff(c47, plain, (! [X0:knowheyan] : $true), inference(cnf_transformation, [status(thm)], [f38])).
tff(p109, plain, (! [X0:knowheyan] : (collage_painting = entry_of(X0) | (holography = entry_of(X0) | (laser_etching = entry_of(X0) | reconstituted_materials_sculpture = entry_of(X0))))), inference(superposition, [status(thm)], [c19, c47])).
tff(p282, plain, (collage_painting != collage_painting | (holography = entry_of(a) | (laser_etching = entry_of(a) | reconstituted_materials_sculpture = entry_of(a)))), inference(superposition, [status(thm)], [c27, p109])).
tff(p283, plain, (holography = entry_of(a) | (laser_etching = entry_of(a) | reconstituted_materials_sculpture = entry_of(a))), inference(equality_resolution, [status(thm)], [p282])).
tff(p284, plain, (laser_etching = entry_of(a) | reconstituted_materials_sculpture = entry_of(a)), inference(resolution, [status(thm)], [c24, p283])).
tff(p285, plain, reconstituted_materials_sculpture = entry_of(a), inference(resolution, [status(thm)], [c36, p284])).
tff(p344, plain, ~ (spl0), inference(resolution, [status(thm)], [p39, p285])).
tff(sct2, plain, ~ (spl0), inference(avatar_contradiction_clause, [status(thm)], [p344])).
tff(sdef52, definition, (spl52 <=> reconstituted_materials_sculpture != entry_of(b)), introduced(definition, [new_symbols(naming, [spl52])], [avatar_definition])).
tff(p363, plain, (reconstituted_materials_sculpture != entry_of(b) | ~ (spl52)), inference(avatar_component_clause, [status(thm)], [sdef52])).
tff(sdef19, definition, (spl19 <=> reconstituted_materials_sculpture = entry_of(b)), introduced(definition, [new_symbols(naming, [spl19])], [avatar_definition])).
tff(p289, plain, (reconstituted_materials_sculpture = entry_of(b) | ~ (spl19)), inference(avatar_component_clause, [status(thm)], [sdef19])).
tff(p364, plain, (~ (spl19) | ~ (spl52)), inference(resolution, [status(thm)], [p363, p289])).
tff(sct3, plain, (~ (spl19) | ~ (spl52)), inference(avatar_contradiction_clause, [status(thm)], [p364])).
tff(sdef56, definition, (spl56 <=> reconstituted_materials_sculpture != entry_of(d)), introduced(definition, [new_symbols(naming, [spl56])], [avatar_definition])).
tff(p375, plain, (reconstituted_materials_sculpture != entry_of(d) | ~ (spl56)), inference(avatar_component_clause, [status(thm)], [sdef56])).
tff(sdef26, definition, (spl26 <=> reconstituted_materials_sculpture = entry_of(d)), introduced(definition, [new_symbols(naming, [spl26])], [avatar_definition])).
tff(p302, plain, (reconstituted_materials_sculpture = entry_of(d) | ~ (spl26)), inference(avatar_component_clause, [status(thm)], [sdef26])).
tff(p376, plain, (~ (spl26) | ~ (spl56)), inference(resolution, [status(thm)], [p375, p302])).
tff(sct5, plain, (~ (spl26) | ~ (spl56)), inference(avatar_contradiction_clause, [status(thm)], [p376])).
tff(sdef61, definition, (spl61 <=> holography != entry_of(d)), introduced(definition, [new_symbols(naming, [spl61])], [avatar_definition])).
tff(p433, plain, (holography != entry_of(d) | ~ (spl61)), inference(avatar_component_clause, [status(thm)], [sdef61])).
tff(sdef24, definition, (spl24 <=> holography = entry_of(d)), introduced(definition, [new_symbols(naming, [spl24])], [avatar_definition])).
tff(p300, plain, (holography = entry_of(d) | ~ (spl24)), inference(avatar_component_clause, [status(thm)], [sdef24])).
tff(p434, plain, (~ (spl24) | ~ (spl61)), inference(resolution, [status(thm)], [p433, p300])).
tff(sct6, plain, (~ (spl24) | ~ (spl61)), inference(avatar_contradiction_clause, [status(thm)], [p434])).
tff(sdef65, definition, (spl65 <=> laser_etching != entry_of(d)), introduced(definition, [new_symbols(naming, [spl65])], [avatar_definition])).
tff(p552, plain, (laser_etching != entry_of(d) | ~ (spl65)), inference(avatar_component_clause, [status(thm)], [sdef65])).
tff(sdef25, definition, (spl25 <=> laser_etching = entry_of(d)), introduced(definition, [new_symbols(naming, [spl25])], [avatar_definition])).
tff(p301, plain, (laser_etching = entry_of(d) | ~ (spl25)), inference(avatar_component_clause, [status(thm)], [sdef25])).
tff(p553, plain, (~ (spl25) | ~ (spl65)), inference(resolution, [status(thm)], [p552, p301])).
tff(sct8, plain, (~ (spl25) | ~ (spl65)), inference(avatar_contradiction_clause, [status(thm)], [p553])).
tff(f1, axiom, a != c, file('input', a_not_c)).
tff(c1, plain, a != c, inference(cnf_transformation, [status(thm)], [f1])).
tff(sdef34, definition, (spl34 <=> second = place_of(a)), introduced(definition, [new_symbols(naming, [spl34])], [avatar_definition])).
tff(p314, plain, (second = place_of(a) | ~ (spl34)), inference(avatar_component_clause, [status(thm)], [sdef34])).
tff(f22, axiom, (! [X:knowheyan,Y:knowheyan] : (X != Y => place_of(X) != place_of(Y))), file('input', unique_places)).
tff(c22, plain, (! [X0:knowheyan,X1:knowheyan] : (X0 = X1 | place_of(X0) != place_of(X1))), inference(cnf_transformation, [status(thm)], [f22])).
tff(f30, plain, $true, introduced(tautology, [])).
tff(f30_nnf, plain, $true, inference(nnf_transformation, [status(thm)], [f30])).
tff(c39, plain, $true, inference(cnf_transformation, [status(esa)], [f30_nnf])).
tff(p81, plain, (! [X0:knowheyan] : (a = X0 | place_of(X0) != place_of(a))), inference(superposition, [status(thm)], [c22, c39])).
tff(p480, plain, (! [X0:knowheyan] : (a = X0 | (second != place_of(X0) | ~ (spl34)))), inference(demodulation, [status(thm)], [p314, p81])).
tff(f32, plain, $true, introduced(tautology, [])).
tff(f32_nnf, plain, $true, inference(nnf_transformation, [status(thm)], [f32])).
tff(c41, plain, $true, inference(cnf_transformation, [status(esa)], [f32_nnf])).
tff(p500, plain, (a = c | (second != place_of(c) | ~ (spl34))), inference(superposition, [status(thm)], [p480, c41])).
tff(p501, plain, (second != place_of(c) | ~ (spl34)), inference(resolution, [status(thm)], [c1, p500])).
tff(sdef40, definition, (spl40 <=> second = place_of(c)), introduced(definition, [new_symbols(naming, [spl40])], [avatar_definition])).
tff(p327, plain, (second = place_of(c) | ~ (spl40)), inference(avatar_component_clause, [status(thm)], [sdef40])).
tff(p589, plain, (~ (spl34) | ~ (spl40)), inference(resolution, [status(thm)], [p501, p327])).
tff(sct10, plain, (~ (spl34) | ~ (spl40)), inference(avatar_contradiction_clause, [status(thm)], [p589])).
tff(sdef23, definition, (spl23 <=> reconstituted_materials_sculpture = entry_of(c)), introduced(definition, [new_symbols(naming, [spl23])], [avatar_definition])).
tff(p295, plain, (reconstituted_materials_sculpture = entry_of(c) | ~ (spl23)), inference(avatar_component_clause, [status(thm)], [sdef23])).
tff(sdef17, definition, (spl17 <=> reconstituted_materials_sculpture = entry_of(a)), introduced(definition, [new_symbols(naming, [spl17])], [avatar_definition])).
tff(p280, plain, (reconstituted_materials_sculpture = entry_of(a) | ~ (spl17)), inference(avatar_component_clause, [status(thm)], [sdef17])).
tff(f21, axiom, (! [X:knowheyan,Y:knowheyan] : (X != Y => entry_of(X) != entry_of(Y))), file('input', unique_entrys)).
tff(c21, plain, (! [X0:knowheyan,X1:knowheyan] : (X0 = X1 | entry_of(X0) != entry_of(X1))), inference(cnf_transformation, [status(thm)], [f21])).
tff(p59, plain, (! [X0:knowheyan] : (a = X0 | entry_of(X0) != entry_of(a))), inference(superposition, [status(thm)], [c21, c39])).
tff(p350, plain, (! [X0:knowheyan] : (a = X0 | (reconstituted_materials_sculpture != entry_of(X0) | ~ (spl17)))), inference(demodulation, [status(thm)], [p280, p59])).
tff(p389, plain, (a = c | (reconstituted_materials_sculpture != entry_of(c) | ~ (spl17))), inference(superposition, [status(thm)], [p350, c41])).
tff(p390, plain, (reconstituted_materials_sculpture != entry_of(c) | ~ (spl17)), inference(resolution, [status(thm)], [c1, p389])).
tff(p661, plain, (reconstituted_materials_sculpture != reconstituted_materials_sculpture | (~ (spl17) | ~ (spl23))), inference(demodulation, [status(thm)], [p295, p390])).
tff(p662, plain, (~ (spl17) | ~ (spl23)), inference(equality_resolution, [status(thm)], [p661])).
tff(sct15, plain, (~ (spl17) | ~ (spl23)), inference(avatar_contradiction_clause, [status(thm)], [p662])).
tff(f2, axiom, a != d, file('input', a_not_d)).
tff(c2, plain, a != d, inference(cnf_transformation, [status(thm)], [f2])).
tff(sdef35, definition, (spl35 <=> third = place_of(a)), introduced(definition, [new_symbols(naming, [spl35])], [avatar_definition])).
tff(p315, plain, (third = place_of(a) | ~ (spl35)), inference(avatar_component_clause, [status(thm)], [sdef35])).
tff(p1013, plain, (! [X0:knowheyan] : (a = X0 | (third != place_of(X0) | ~ (spl35)))), inference(demodulation, [status(thm)], [p315, p81])).
tff(f33, plain, $true, introduced(tautology, [])).
tff(f33_nnf, plain, $true, inference(nnf_transformation, [status(thm)], [f33])).
tff(c42, plain, $true, inference(cnf_transformation, [status(esa)], [f33_nnf])).
tff(p1052, plain, (a = d | (third != place_of(d) | ~ (spl35))), inference(superposition, [status(thm)], [p1013, c42])).
tff(p1053, plain, (third != place_of(d) | ~ (spl35)), inference(resolution, [status(thm)], [c2, p1052])).
tff(sdef44, definition, (spl44 <=> third = place_of(d)), introduced(definition, [new_symbols(naming, [spl44])], [avatar_definition])).
tff(p332, plain, (third = place_of(d) | ~ (spl44)), inference(avatar_component_clause, [status(thm)], [sdef44])).
tff(p1080, plain, (~ (spl35) | ~ (spl44)), inference(resolution, [status(thm)], [p1053, p332])).
tff(sct18, plain, (~ (spl35) | ~ (spl44)), inference(avatar_contradiction_clause, [status(thm)], [p1080])).
tff(sdef101, definition, (spl101 <=> second != place_of(b)), introduced(definition, [new_symbols(naming, [spl101])], [avatar_definition])).
tff(p1354, plain, (second != place_of(b) | ~ (spl101)), inference(avatar_component_clause, [status(thm)], [sdef101])).
tff(sdef38, definition, (spl38 <=> second = place_of(b)), introduced(definition, [new_symbols(naming, [spl38])], [avatar_definition])).
tff(p323, plain, (second = place_of(b) | ~ (spl38)), inference(avatar_component_clause, [status(thm)], [sdef38])).
tff(p1355, plain, (~ (spl38) | ~ (spl101)), inference(resolution, [status(thm)], [p1354, p323])).
tff(sct23, plain, (~ (spl38) | ~ (spl101)), inference(avatar_contradiction_clause, [status(thm)], [p1355])).
tff(sdef102, definition, (spl102 <=> second != place_of(c)), introduced(definition, [new_symbols(naming, [spl102])], [avatar_definition])).
tff(p1361, plain, (second != place_of(c) | ~ (spl102)), inference(avatar_component_clause, [status(thm)], [sdef102])).
tff(p1362, plain, (~ (spl40) | ~ (spl102)), inference(resolution, [status(thm)], [p1361, p327])).
tff(sct24, plain, (~ (spl40) | ~ (spl102)), inference(avatar_contradiction_clause, [status(thm)], [p1362])).
tff(sdef103, definition, (spl103 <=> second != place_of(d)), introduced(definition, [new_symbols(naming, [spl103])], [avatar_definition])).
tff(p1365, plain, (second != place_of(d) | ~ (spl103)), inference(avatar_component_clause, [status(thm)], [sdef103])).
tff(sdef43, definition, (spl43 <=> second = place_of(d)), introduced(definition, [new_symbols(naming, [spl43])], [avatar_definition])).
tff(p331, plain, (second = place_of(d) | ~ (spl43)), inference(avatar_component_clause, [status(thm)], [sdef43])).
tff(p1366, plain, (~ (spl43) | ~ (spl103)), inference(resolution, [status(thm)], [p1365, p331])).
tff(sct25, plain, (~ (spl43) | ~ (spl103)), inference(avatar_contradiction_clause, [status(thm)], [p1366])).
tff(f26, axiom, (place_of(b) != fourth & (! [X:knowheyan] : (entry_of(X) = laser_etching => place_of(X) != fourth))), file('input', fourth_info2)).
tff(c32, plain, (! [X0:knowheyan] : (entry_of(X0) != laser_etching | place_of(X0) != fourth)), inference(cnf_transformation, [status(thm)], [f26])).
tff(p531, plain, (laser_etching != laser_etching | (fourth != place_of(c) | ~ (spl22))), inference(superposition, [status(thm)], [c32, p294])).
tff(p532, plain, (fourth != place_of(c) | ~ (spl22)), inference(equality_resolution, [status(thm)], [p531])).
tff(sdef41, definition, (spl41 <=> fourth = place_of(c)), introduced(definition, [new_symbols(naming, [spl41])], [avatar_definition])).
tff(p328, plain, (fourth = place_of(c) | ~ (spl41)), inference(avatar_component_clause, [status(thm)], [sdef41])).
tff(p1388, plain, (~ (spl22) | ~ (spl41)), inference(resolution, [status(thm)], [p532, p328])).
tff(sct26, plain, (~ (spl22) | ~ (spl41)), inference(avatar_contradiction_clause, [status(thm)], [p1388])).
tff(sdef21, definition, (spl21 <=> holography = entry_of(c)), introduced(definition, [new_symbols(naming, [spl21])], [avatar_definition])).
tff(p293, plain, (holography = entry_of(c) | ~ (spl21)), inference(avatar_component_clause, [status(thm)], [sdef21])).
tff(f24, axiom, (! [X:knowheyan] : (place_of(X) = fourth => (entry_of(X) != reconstituted_materials_sculpture & entry_of(X) != holography))), file('input', fourth_info)).
tff(c26, plain, (! [X0:knowheyan] : (place_of(X0) != fourth | entry_of(X0) != holography)), inference(cnf_transformation, [status(thm)], [f24])).
tff(p1444, plain, (fourth != fourth | (holography != entry_of(c) | ~ (spl41))), inference(superposition, [status(thm)], [c26, p328])).
tff(p1445, plain, (holography != entry_of(c) | ~ (spl41)), inference(equality_resolution, [status(thm)], [p1444])).
tff(p1997, plain, (holography != holography | (~ (spl21) | ~ (spl41))), inference(demodulation, [status(thm)], [p293, p1445])).
tff(p1998, plain, (~ (spl21) | ~ (spl41)), inference(equality_resolution, [status(thm)], [p1997])).
tff(sct34, plain, (~ (spl21) | ~ (spl41)), inference(avatar_contradiction_clause, [status(thm)], [p1998])).
tff(sdef123, definition, (spl123 <=> (! [X0:knowheyan] : fourth != place_of(X0))), introduced(definition, [new_symbols(naming, [spl123])], [avatar_definition])).
tff(p1667, plain, (! [X0:knowheyan] : (fourth != place_of(X0) | ~ (spl123))), inference(avatar_component_clause, [status(thm)], [sdef123])).
tff(sdef36, definition, (spl36 <=> fourth = place_of(a)), introduced(definition, [new_symbols(naming, [spl36])], [avatar_definition])).
tff(p316, plain, (fourth = place_of(a) | ~ (spl36)), inference(avatar_component_clause, [status(thm)], [sdef36])).
tff(p2309, plain, (fourth != fourth | (~ (spl36) | ~ (spl123))), inference(superposition, [status(thm)], [p1667, p316])).
tff(p2310, plain, (~ (spl36) | ~ (spl123)), inference(equality_resolution, [status(thm)], [p2309])).
tff(sct39, plain, (~ (spl36) | ~ (spl123)), inference(avatar_contradiction_clause, [status(thm)], [p2310])).
tff(sdef45, definition, (spl45 <=> fourth = place_of(d)), introduced(definition, [new_symbols(naming, [spl45])], [avatar_definition])).
tff(p333, plain, (fourth = place_of(d) | ~ (spl45)), inference(avatar_component_clause, [status(thm)], [sdef45])).
tff(p1883, plain, (laser_etching != laser_etching | (fourth != place_of(d) | ~ (spl25))), inference(superposition, [status(thm)], [c32, p301])).
tff(p1884, plain, (fourth != place_of(d) | ~ (spl25)), inference(equality_resolution, [status(thm)], [p1883])).
tff(p2999, plain, (fourth != fourth | (~ (spl25) | ~ (spl45))), inference(demodulation, [status(thm)], [p333, p1884])).
tff(p3000, plain, (~ (spl25) | ~ (spl45)), inference(equality_resolution, [status(thm)], [p2999])).
tff(sct45, plain, (~ (spl25) | ~ (spl45)), inference(avatar_contradiction_clause, [status(thm)], [p3000])).
tff(f29, conjecture, (entry_of(a) = reconstituted_materials_sculpture & (entry_of(b) = holography & (entry_of(c) = laser_etching & entry_of(d) = collage_painting))), file('input', entries)).
tff(f29_neg, negated_conjecture, ~ ((entry_of(a) = reconstituted_materials_sculpture & (entry_of(b) = holography & (entry_of(c) = laser_etching & entry_of(d) = collage_painting)))), inference(negated_conjecture, [status(cth)], [f29])).
tff(f29_nnf, plain, (entry_of(a) != reconstituted_materials_sculpture | (entry_of(b) != holography | (entry_of(c) != laser_etching | entry_of(d) != collage_painting))), inference(nnf_transformation, [status(thm)], [f29_neg])).
tff(f29_sk, plain, (entry_of(a) != reconstituted_materials_sculpture | (entry_of(b) != holography | (entry_of(c) != laser_etching | entry_of(d) != collage_painting))), inference(skolemisation, [status(esa)], [f29_nnf])).
tff(c38, plain, (entry_of(a) != reconstituted_materials_sculpture | (entry_of(b) != holography | (entry_of(c) != laser_etching | entry_of(d) != collage_painting))), inference(cnf_transformation, [status(esa)], [f29_sk])).
tff(sdef3, definition, (spl3 <=> collage_painting != entry_of(d)), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
tff(ssp0, plain, (spl0 | (spl1 | (spl2 | spl3))), inference(avatar_split_clause, [status(thm)], [c38, sdef0, sdef1, sdef2, sdef3])).
tff(f31, plain, $true, introduced(tautology, [])).
tff(f31_nnf, plain, $true, inference(nnf_transformation, [status(thm)], [f31])).
tff(c40, plain, $true, inference(cnf_transformation, [status(esa)], [f31_nnf])).
tff(p60, plain, (! [X0:knowheyan] : (b = X0 | entry_of(X0) != entry_of(b))), inference(superposition, [status(thm)], [c21, c40])).
tff(p256, plain, (! [X0:knowheyan] : (collage_painting != entry_of(b) | (b = X0 | (holography = entry_of(X0) | (laser_etching = entry_of(X0) | reconstituted_materials_sculpture = entry_of(X0)))))), inference(superposition, [status(thm)], [p60, p109])).
tff(sdef4, definition, (spl4 <=> collage_painting != entry_of(b)), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
tff(sdef5, definition, (spl5 <=> (! [X0:knowheyan] : (b = X0 | (holography = entry_of(X0) | (laser_etching = entry_of(X0) | reconstituted_materials_sculpture = entry_of(X0)))))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
tff(ssp1, plain, (spl4 | spl5), inference(avatar_split_clause, [status(thm)], [p256, sdef4, sdef5])).
tff(c28_pre, plain, (! [X0:knowheyan] : (entry_of(X0) != collage_painting | X0 != c)), inference(cnf_transformation, [status(thm)], [f25])).
tff(c28, plain, entry_of(c) != collage_painting, inference(equality_resolution_with_deletion, [status(thm)], [c28_pre])).
tff(p297, plain, (collage_painting != collage_painting | (holography = entry_of(c) | (laser_etching = entry_of(c) | reconstituted_materials_sculpture = entry_of(c)))), inference(superposition, [status(thm)], [c28, p109])).
tff(p298, plain, (holography = entry_of(c) | (laser_etching = entry_of(c) | reconstituted_materials_sculpture = entry_of(c))), inference(equality_resolution, [status(thm)], [p297])).
tff(ssp12, plain, (spl21 | (spl22 | spl23)), inference(avatar_split_clause, [status(thm)], [p298, sdef21, sdef22, sdef23])).
tff(c23, plain, place_of(a) != first, inference(cnf_transformation, [status(thm)], [f23])).
tff(f20, axiom, (! [X:place] : (X = first | (X = second | (X = third | X = fourth)))), file('input', only_places)).
tff(c20, plain, (! [X0:place] : (X0 = first | (X0 = second | (X0 = third | X0 = fourth)))), inference(cnf_transformation, [status(thm)], [f20])).
tff(f43, plain, (! [X1:knowheyan] : $true), introduced(tautology, [])).
tff(c52, plain, (! [X0:knowheyan] : $true), inference(cnf_transformation, [status(thm)], [f43])).
tff(p111, plain, (! [X0:knowheyan] : (first = place_of(X0) | (second = place_of(X0) | (third = place_of(X0) | fourth = place_of(X0))))), inference(superposition, [status(thm)], [c20, c52])).
tff(p317, plain, (first != first | (second = place_of(a) | (third = place_of(a) | fourth = place_of(a)))), inference(superposition, [status(thm)], [c23, p111])).
tff(p318, plain, (second = place_of(a) | (third = place_of(a) | fourth = place_of(a))), inference(equality_resolution, [status(thm)], [p317])).
tff(ssp18, plain, (spl34 | (spl35 | spl36)), inference(avatar_split_clause, [status(thm)], [p318, sdef34, sdef35, sdef36])).
tff(c31, plain, place_of(b) != fourth, inference(cnf_transformation, [status(thm)], [f26])).
tff(f27, axiom, (place_of(b) != third & place_of(c) != third), file('input', third_info)).
tff(c33, plain, place_of(b) != third, inference(cnf_transformation, [status(thm)], [f27])).
tff(p82, plain, (! [X0:knowheyan] : (b = X0 | place_of(X0) != place_of(b))), inference(superposition, [status(thm)], [c22, c40])).
tff(p319, plain, (! [X0:knowheyan] : (first != place_of(X0) | (b = X0 | (second = place_of(b) | (third = place_of(b) | fourth = place_of(b)))))), inference(superposition, [status(thm)], [p82, p111])).
tff(p320, plain, (! [X0:knowheyan] : (first != place_of(X0) | (b = X0 | (second = place_of(b) | fourth = place_of(b))))), inference(resolution, [status(thm)], [c33, p319])).
tff(p321, plain, (! [X0:knowheyan] : (first != place_of(X0) | (b = X0 | second = place_of(b)))), inference(resolution, [status(thm)], [c31, p320])).
tff(sdef37, definition, (spl37 <=> (! [X0:knowheyan] : (first != place_of(X0) | b = X0))), introduced(definition, [new_symbols(naming, [spl37])], [avatar_definition])).
tff(ssp19, plain, (spl37 | spl38), inference(avatar_split_clause, [status(thm)], [p321, sdef37, sdef38])).
tff(c35, plain, entry_of(b) != laser_etching, inference(cnf_transformation, [status(thm)], [f28])).
tff(p257, plain, (collage_painting != entry_of(b) | ~ (spl4)), inference(avatar_component_clause, [status(thm)], [sdef4])).
tff(p335, plain, (collage_painting != collage_painting | (holography = entry_of(b) | (laser_etching = entry_of(b) | (reconstituted_materials_sculpture = entry_of(b) | ~ (spl4))))), inference(superposition, [status(thm)], [p257, p109])).
tff(p336, plain, (holography = entry_of(b) | (laser_etching = entry_of(b) | (reconstituted_materials_sculpture = entry_of(b) | ~ (spl4)))), inference(equality_resolution, [status(thm)], [p335])).
tff(p337, plain, (holography = entry_of(b) | (reconstituted_materials_sculpture = entry_of(b) | ~ (spl4))), inference(resolution, [status(thm)], [c35, p336])).
tff(ssp22, plain, (~ (spl4) | (spl18 | spl19)), inference(avatar_split_clause, [status(thm)], [p337, sdef18, sdef19])).
tff(p345, plain, reconstituted_materials_sculpture = entry_of(a), inference(avatar_contradiction_clause, [status(thm)], [p344, sdef0])).
tff(ssp25, plain, spl17, inference(avatar_split_clause, [status(thm)], [p345, sdef17])).
tff(c34, plain, place_of(c) != third, inference(cnf_transformation, [status(thm)], [f27])).
tff(sdef29, definition, (spl29 <=> first != place_of(c)), introduced(definition, [new_symbols(naming, [spl29])], [avatar_definition])).
tff(p307, plain, (first != place_of(c) | ~ (spl29)), inference(avatar_component_clause, [status(thm)], [sdef29])).
tff(p475, plain, (first != first | (second = place_of(c) | (third = place_of(c) | (fourth = place_of(c) | ~ (spl29))))), inference(superposition, [status(thm)], [p307, p111])).
tff(p476, plain, (second = place_of(c) | (third = place_of(c) | (fourth = place_of(c) | ~ (spl29)))), inference(equality_resolution, [status(thm)], [p475])).
tff(p477, plain, (second = place_of(c) | (fourth = place_of(c) | ~ (spl29))), inference(resolution, [status(thm)], [c34, p476])).
tff(ssp34, plain, (~ (spl29) | (spl40 | spl41)), inference(avatar_split_clause, [status(thm)], [p477, sdef40, sdef41])).
tff(sdef31, definition, (spl31 <=> first != place_of(d)), introduced(definition, [new_symbols(naming, [spl31])], [avatar_definition])).
tff(p310, plain, (first != place_of(d) | ~ (spl31)), inference(avatar_component_clause, [status(thm)], [sdef31])).
tff(p478, plain, (first != first | (second = place_of(d) | (third = place_of(d) | (fourth = place_of(d) | ~ (spl31))))), inference(superposition, [status(thm)], [p310, p111])).
tff(p479, plain, (second = place_of(d) | (third = place_of(d) | (fourth = place_of(d) | ~ (spl31)))), inference(equality_resolution, [status(thm)], [p478])).
tff(ssp35, plain, (~ (spl31) | (spl43 | (spl44 | spl45))), inference(avatar_split_clause, [status(thm)], [p479, sdef43, sdef44, sdef45])).
tff(f0, axiom, a != b, file('input', a_not_b)).
tff(c0, plain, a != b, inference(cnf_transformation, [status(thm)], [f0])).
tff(p387, plain, (a = b | (reconstituted_materials_sculpture != entry_of(b) | ~ (spl17))), inference(superposition, [status(thm)], [p350, c40])).
tff(p388, plain, (reconstituted_materials_sculpture != entry_of(b) | ~ (spl17)), inference(resolution, [status(thm)], [c0, p387])).
tff(ssp36, plain, (~ (spl17) | spl52), inference(avatar_split_clause, [status(thm)], [p388, sdef52])).
tff(p391, plain, (a = d | (reconstituted_materials_sculpture != entry_of(d) | ~ (spl17))), inference(superposition, [status(thm)], [p350, c42])).
tff(p392, plain, (reconstituted_materials_sculpture != entry_of(d) | ~ (spl17)), inference(resolution, [status(thm)], [c2, p391])).
tff(ssp37, plain, (~ (spl17) | spl56), inference(avatar_split_clause, [status(thm)], [p392, sdef56])).
tff(f5, axiom, c != d, file('input', c_not_d)).
tff(c5, plain, c != d, inference(cnf_transformation, [status(thm)], [f5])).
tff(p61, plain, (! [X0:knowheyan] : (c = X0 | entry_of(X0) != entry_of(c))), inference(superposition, [status(thm)], [c21, c41])).
tff(p409, plain, (! [X0:knowheyan] : (c = X0 | (holography != entry_of(X0) | ~ (spl21)))), inference(demodulation, [status(thm)], [p293, p61])).
tff(p451, plain, (c = d | (holography != entry_of(d) | ~ (spl21))), inference(superposition, [status(thm)], [p409, c42])).
tff(p452, plain, (holography != entry_of(d) | ~ (spl21)), inference(resolution, [status(thm)], [c5, p451])).
tff(ssp38, plain, (~ (spl21) | spl61), inference(avatar_split_clause, [status(thm)], [p452, sdef61])).
tff(p526, plain, (! [X0:knowheyan] : (c = X0 | (laser_etching != entry_of(X0) | ~ (spl22)))), inference(demodulation, [status(thm)], [p294, p61])).
tff(p568, plain, (c = d | (laser_etching != entry_of(d) | ~ (spl22))), inference(superposition, [status(thm)], [p526, c42])).
tff(p569, plain, (laser_etching != entry_of(d) | ~ (spl22)), inference(resolution, [status(thm)], [c5, p568])).
tff(ssp41, plain, (~ (spl22) | spl65), inference(avatar_split_clause, [status(thm)], [p569, sdef65])).
tff(sdef16, definition, (spl16 <=> (! [X0:knowheyan] : (collage_painting != entry_of(X0) | a = X0))), introduced(definition, [new_symbols(naming, [spl16])], [avatar_definition])).
tff(p279, plain, (! [X0:knowheyan] : (collage_painting != entry_of(X0) | (a = X0 | ~ (spl16)))), inference(avatar_component_clause, [status(thm)], [sdef16])).
tff(p684, plain, (a = b | (collage_painting != entry_of(b) | ~ (spl16))), inference(superposition, [status(thm)], [p279, c40])).
tff(p685, plain, (collage_painting != entry_of(b) | ~ (spl16)), inference(resolution, [status(thm)], [c0, p684])).
tff(ssp57, plain, (~ (spl16) | spl4), inference(avatar_split_clause, [status(thm)], [p685, sdef4])).
tff(p42, plain, (collage_painting != entry_of(d) | ~ (spl3)), inference(avatar_component_clause, [status(thm)], [sdef3])).
tff(p1186, plain, (collage_painting != collage_painting | (holography = entry_of(d) | (laser_etching = entry_of(d) | (reconstituted_materials_sculpture = entry_of(d) | ~ (spl3))))), inference(superposition, [status(thm)], [p42, p109])).
tff(p1187, plain, (holography = entry_of(d) | (laser_etching = entry_of(d) | (reconstituted_materials_sculpture = entry_of(d) | ~ (spl3)))), inference(equality_resolution, [status(thm)], [p1186])).
tff(ssp67, plain, (~ (spl3) | (spl24 | (spl25 | spl26))), inference(avatar_split_clause, [status(thm)], [p1187, sdef24, sdef25, sdef26])).
tff(c37, plain, (! [X0:knowheyan] : (entry_of(X0) != laser_etching | place_of(X0) != second)), inference(cnf_transformation, [status(thm)], [f28])).
tff(c30, plain, (! [X0:knowheyan] : (entry_of(X0) != collage_painting | place_of(X0) != second)), inference(cnf_transformation, [status(thm)], [f25])).
tff(p253, plain, (! [X0:knowheyan] : (collage_painting != collage_painting | (second != place_of(X0) | (holography = entry_of(X0) | (laser_etching = entry_of(X0) | reconstituted_materials_sculpture = entry_of(X0)))))), inference(superposition, [status(thm)], [c30, p109])).
tff(p254, plain, (! [X0:knowheyan] : (second != place_of(X0) | (holography = entry_of(X0) | (laser_etching = entry_of(X0) | reconstituted_materials_sculpture = entry_of(X0))))), inference(equality_resolution, [status(thm)], [p253])).
tff(p255, plain, (! [X0:knowheyan] : (second != place_of(X0) | (holography = entry_of(X0) | reconstituted_materials_sculpture = entry_of(X0)))), inference(resolution, [status(thm)], [c37, p254])).
tff(p1352, plain, (holography != holography | (second != place_of(b) | (reconstituted_materials_sculpture = entry_of(b) | ~ (spl1)))), inference(superposition, [status(thm)], [p40, p255])).
tff(p1353, plain, (second != place_of(b) | (reconstituted_materials_sculpture = entry_of(b) | ~ (spl1))), inference(equality_resolution, [status(thm)], [p1352])).
tff(ssp89, plain, (~ (spl1) | (spl19 | spl101)), inference(avatar_split_clause, [status(thm)], [p1353, sdef19, sdef101])).
tff(p1363, plain, (holography != holography | (second != place_of(d) | (reconstituted_materials_sculpture = entry_of(d) | ~ (spl61)))), inference(superposition, [status(thm)], [p433, p255])).
tff(p1364, plain, (second != place_of(d) | (reconstituted_materials_sculpture = entry_of(d) | ~ (spl61))), inference(equality_resolution, [status(thm)], [p1363])).
tff(ssp92, plain, (~ (spl61) | (spl26 | spl103)), inference(avatar_split_clause, [status(thm)], [p1364, sdef26, sdef103])).
tff(p533, plain, (laser_etching != laser_etching | (second != place_of(c) | ~ (spl22))), inference(superposition, [status(thm)], [c37, p294])).
tff(p534, plain, (second != place_of(c) | ~ (spl22)), inference(equality_resolution, [status(thm)], [p533])).
tff(ssp106, plain, (~ (spl22) | spl102), inference(avatar_split_clause, [status(thm)], [p534, sdef102])).
tff(f3, axiom, b != c, file('input', b_not_c)).
tff(c3, plain, b != c, inference(cnf_transformation, [status(thm)], [f3])).
tff(p322, plain, (! [X0:knowheyan] : (first != place_of(X0) | (b = X0 | ~ (spl37)))), inference(avatar_component_clause, [status(thm)], [sdef37])).
tff(p820, plain, (b = c | (first != place_of(c) | ~ (spl37))), inference(superposition, [status(thm)], [p322, c41])).
tff(p821, plain, (first != place_of(c) | ~ (spl37)), inference(resolution, [status(thm)], [c3, p820])).
tff(ssp109, plain, (~ (spl37) | spl29), inference(avatar_split_clause, [status(thm)], [p821, sdef29])).
tff(f4, axiom, b != d, file('input', b_not_d)).
tff(c4, plain, b != d, inference(cnf_transformation, [status(thm)], [f4])).
tff(p822, plain, (b = d | (first != place_of(d) | ~ (spl37))), inference(superposition, [status(thm)], [p322, c42])).
tff(p823, plain, (first != place_of(d) | ~ (spl37)), inference(resolution, [status(thm)], [c4, p822])).
tff(ssp111, plain, (~ (spl37) | spl31), inference(avatar_split_clause, [status(thm)], [p823, sdef31])).
tff(p258, plain, (! [X0:knowheyan] : (b = X0 | (holography = entry_of(X0) | (laser_etching = entry_of(X0) | (reconstituted_materials_sculpture = entry_of(X0) | ~ (spl5)))))), inference(avatar_component_clause, [status(thm)], [sdef5])).
tff(p1834, plain, (b = d | (holography = entry_of(d) | (laser_etching = entry_of(d) | (reconstituted_materials_sculpture = entry_of(d) | ~ (spl5))))), inference(superposition, [status(thm)], [p258, c42])).
tff(p1835, plain, (holography = entry_of(d) | (laser_etching = entry_of(d) | (reconstituted_materials_sculpture = entry_of(d) | ~ (spl5)))), inference(resolution, [status(thm)], [c4, p1834])).
tff(ssp152, plain, (~ (spl5) | (spl24 | (spl25 | spl26))), inference(avatar_split_clause, [status(thm)], [p1835, sdef24, sdef25, sdef26])).
tff(c25, plain, (! [X0:knowheyan] : (place_of(X0) != fourth | entry_of(X0) != reconstituted_materials_sculpture)), inference(cnf_transformation, [status(thm)], [f24])).
tff(p2006, plain, (! [X0:knowheyan] : (a = X0 | (fourth != place_of(X0) | ~ (spl36)))), inference(demodulation, [status(thm)], [p316, p81])).
tff(p2039, plain, (! [X0:knowheyan,X1:knowheyan] : (a = X0 | (fourth != place_of(X1) | (entry_of(X0) != entry_of(X1) | ~ (spl36))))), inference(superposition, [status(thm)], [p2006, c21])).
tff(p2260, plain, (! [X0:knowheyan,X1:knowheyan] : (collage_painting != entry_of(X0) | (fourth != place_of(X1) | (a = X0 | (holography = entry_of(X1) | (laser_etching = entry_of(X1) | (reconstituted_materials_sculpture = entry_of(X1) | ~ (spl36)))))))), inference(superposition, [status(thm)], [p2039, p109])).
tff(p2261, plain, (! [X0:knowheyan,X1:knowheyan] : (collage_painting != entry_of(X0) | (fourth != place_of(X1) | (a = X0 | (holography = entry_of(X1) | (laser_etching = entry_of(X1) | ~ (spl36))))))), inference(resolution, [status(thm)], [c25, p2260])).
tff(p2262, plain, (! [X0:knowheyan,X1:knowheyan] : (collage_painting != entry_of(X0) | (fourth != place_of(X1) | (a = X0 | (laser_etching = entry_of(X1) | ~ (spl36)))))), inference(resolution, [status(thm)], [c26, p2261])).
tff(p2263, plain, (! [X0:knowheyan,X1:knowheyan] : (collage_painting != entry_of(X0) | (fourth != place_of(X1) | (a = X0 | ~ (spl36))))), inference(resolution, [status(thm)], [c32, p2262])).
tff(ssp181, plain, (~ (spl36) | (spl16 | spl123)), inference(avatar_split_clause, [status(thm)], [p2263, sdef16, sdef123])).
tff(p449, plain, (b = c | (holography != entry_of(b) | ~ (spl21))), inference(superposition, [status(thm)], [p409, c40])).
tff(p450, plain, (holography != entry_of(b) | ~ (spl21)), inference(resolution, [status(thm)], [c3, p449])).
tff(ssp236, plain, (~ (spl21) | spl1), inference(avatar_split_clause, [status(thm)], [p450, sdef1])).
tff(p62, plain, (! [X0:knowheyan] : (d = X0 | entry_of(X0) != entry_of(d))), inference(superposition, [status(thm)], [c21, c42])).
tff(p1190, plain, (! [X0:knowheyan] : (d = X0 | (holography != entry_of(X0) | ~ (spl24)))), inference(demodulation, [status(thm)], [p300, p62])).
tff(p1253, plain, (b = d | (holography != entry_of(b) | ~ (spl24))), inference(superposition, [status(thm)], [p1190, c40])).
tff(p1254, plain, (holography != entry_of(b) | ~ (spl24)), inference(resolution, [status(thm)], [c4, p1253])).
tff(ssp237, plain, (~ (spl24) | spl1), inference(avatar_split_clause, [status(thm)], [p1254, sdef1])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp12, ssp18, ssp19, ssp22, ssp25, ssp34, ssp35, ssp36, ssp37, ssp38, ssp41, ssp57, ssp67, ssp89, ssp92, ssp106, ssp109, ssp111, ssp152, ssp181, ssp236, ssp237, sct0, sct1, sct2, sct3, sct5, sct6, sct8, sct10, sct15, sct18, sct23, sct24, sct25, sct26, sct34, sct39, sct45])).
% SZS output end Proof for input
% SZS output end Proof for input
