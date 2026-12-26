(* ::Package:: *)

(* FusedDotProduct.wl: the rounding error of a fused dot product that cuts its terms at a window, as Vortex's tensor
   core computes it (tests/atp/rtl/vortex/contract.sv, proved of its RTL), as TypeTheory theorems over the natural
   numbers.  The unit adds n + 1 terms, the accumulator and n lanes (n = 4 at the default size).  It cuts every term at
   g, one unit of the window, adds what is left exactly and rounds once.

   Write w = 2^24 and A for the sum of the terms' magnitudes.  The term with the largest exponent is not cut.  Let its
   magnitude be at least w g / e.  Then

     w |r - x| <= (e n + 1) A

   for the result r and the exact sum x: n cuts of at most g each, and one rounding.  With half precision factors a
   lane is one product, e = 1 when they are normal numbers, and the bound is n + 1.  With 8-bit factors a lane is two
   products, already rounded to within v / w of their magnitudes, and the bound for the exact products is e n + 1 + v,
   with e = 2 and v = 8.  A subnormal factor breaks the premise about the largest term, and with it the bound.  As in
   Accumulation.wl a signed value is a difference of two naturals, x = xa - xb, and each statement about |x| is a pair.

     "fdpCut"            n terms, each within g of its cut value, change the sum by at most n g
     "fdpSize"           a sum is at most the sum of the magnitudes
     "fdpStart"          and that is at least the first one
     "fdpError"          the bound above, the first term the one that is not cut
     "fdpLanes"          terms each within v / w of their magnitudes change the sum by at most v / w of A
     "fdpLaneError"      the bound e n + 1 + v for lanes that are themselves rounded
     "fdpMerge"          one fused step with v the bound's factor, n + 1 for half precision, after a computed accumulator: from p |c - s| <= (q - p) A to
                         w p and (w + v) q
     "fdpPowerMonotone"  w^k <= (w + v)^k
     "fdpRunning"        k steps, each adding n products to the accumulator: w^k |c - s| <= ((w + v)^k - w^k) A

   So a half precision dot product of k n terms is within (1 + (n + 1) u)^k - 1 of A, u = 2^-24, against (1 + u)^(k n) - 1 when an
   f32 accumulator adds the same exact products one at a time ("accRunningSum").  docs/research/rounding.md.  Usage,
   with TypeTheory and Accumulation.wl loaded:

     FusedDotProductReport[AccumulationReport[]["Environment"]] *)

BeginPackage["FusedDotProduct`", {"WolframInstitute`TypeTheory`"}]

FusedDotProductReport::usage = "FusedDotProductReport[env] declares each fused dot product theorem in turn on env, the environment AccumulationReport[] gives, and gives <|\"Rows\" -> {{name, outcome, seconds}, ...}, \"Environment\" -> env|>, a theorem that fails with its Failure as the outcome.";

Begin["`Private`"]

SetAttributes[theorem, HoldAll]

addDeclaration[environment_, theorem[name_, statement_, tactics_List]] :=
	Replace[TypeTheoryProof[statement, environment, tactics], {
		p_TypeTheoryProof /; p["Goals"] === {} :> TypeTheoryEnvironment[environment, {TypeTheoryTheorem[name, p]}],
		other_ :> Failure["NotProved", <|"Theorem" -> name, "Result" -> other|>]
	}]

$declarations = ReleaseHold[Hold[{
	(* the cut values q[j] in place of the terms x[j]; the other half by swapping a and b *)
	theorem["fdpCut",
		ForAll[{Typed[g, N0], Typed[xa, N0 -> N0], Typed[xb, N0 -> N0], Typed[qa, N0 -> N0], Typed[qb, N0 -> N0], Typed[za, N0], Typed[zb, N0], Typed[n, N0]},
			Implies[below[j, n, qa[j] + xb[j] <= qb[j] + xa[j] + g],
				"accSum"[qa, za, n] + "accSum"[xb, zb, n] <= "accSum"[qb, zb, n] + "accSum"[xa, za, n] + n g]],
		{"Introduce"[g, xa, xb, qa, qb, za, zb, n], "Induction"[n],
			"Introduce"[h], "Change"[za + zb <= zb + za + 0 g], "LinearArithmetic",
			"Introduce"[m, ih, h],
			"Have"[hm, below[j, m, qa[j] + xb[j] <= qb[j] + xa[j] + g]], "Introduce"[j, hj], "Apply"[h], "LinearArithmetic",
			"Have"[im, "accSum"[qa, za, m] + "accSum"[xb, zb, m] <= "accSum"[qb, zb, m] + "accSum"[xa, za, m] + m g], "Exact"[ih[hm]],
			"Have"[t, qa[m] + xb[m] <= qb[m] + xa[m] + g], "Apply"[h], "LinearArithmetic",
			"Change"[("accSum"[qa, za, m] + qa[m]) + ("accSum"[xb, zb, m] + xb[m]) <= ("accSum"[qb, zb, m] + qb[m]) + ("accSum"[xa, za, m] + xa[m]) + (m + 1) g],
			"LinearArithmetic"}],
	theorem["fdpSize",
		ForAll[{Typed[xa, N0 -> N0], Typed[xb, N0 -> N0], Typed[a, N0 -> N0], Typed[za, N0], Typed[zb, N0], Typed[z0, N0], Typed[n, N0]},
			Implies[za <= zb + z0, Implies[below[j, n, xa[j] <= xb[j] + a[j]],
				"accSum"[xa, za, n] <= "accSum"[xb, zb, n] + "accSum"[a, z0, n]]]],
		{"Introduce"[xa, xb, a, za, zb, z0, n], "Induction"[n],
			"Introduce"[h0, h], "Change"[za <= zb + z0], "Exact"[h0],
			"Introduce"[m, ih, h0, h],
			"Have"[hm, below[j, m, xa[j] <= xb[j] + a[j]]], "Introduce"[j, hj], "Apply"[h], "LinearArithmetic",
			"Have"[im, "accSum"[xa, za, m] <= "accSum"[xb, zb, m] + "accSum"[a, z0, m]], "Exact"[ih[h0, hm]],
			"Have"[t, xa[m] <= xb[m] + a[m]], "Apply"[h], "LinearArithmetic",
			"Change"["accSum"[xa, za, m] + xa[m] <= ("accSum"[xb, zb, m] + xb[m]) + ("accSum"[a, z0, m] + a[m])],
			"LinearArithmetic"}],
	theorem["fdpStart",
		ForAll[{Typed[a, N0 -> N0], Typed[z, N0], Typed[n, N0]}, z <= "accSum"[a, z, n]],
		{"Introduce"[a, z, n], "Induction"[n],
			"Change"[z <= z], "LinearArithmetic",
			"Introduce"[m, ih], "Change"[z <= "accSum"[a, z, m] + a[m]], "LinearArithmetic"}],
	(* the first term z, |z| <= z0, is not cut; x[j] is cut to q[j], |q[j]| <= a[j]; t is the magnitude of the cut sum
	   and r its rounding *)
	theorem["fdpError",
		ForAll[{Typed[w, N0], Typed[g, N0], Typed[e, N0], Typed[xa, N0 -> N0], Typed[xb, N0 -> N0], Typed[qa, N0 -> N0], Typed[qb, N0 -> N0], Typed[a, N0 -> N0],
				Typed[za, N0], Typed[zb, N0], Typed[z0, N0], Typed[ra, N0], Typed[rb, N0], Typed[t, N0], Typed[n, N0]},
			Implies[za <= zb + z0, Implies[zb <= za + z0, Implies[w g <= e z0,
			Implies[below[j, n, qa[j] + xb[j] <= qb[j] + xa[j] + g], Implies[below[j, n, qb[j] + xa[j] <= qa[j] + xb[j] + g],
			Implies[below[j, n, qa[j] <= qb[j] + a[j]], Implies[below[j, n, qb[j] <= qa[j] + a[j]],
			Implies[Or["accSum"[qa, za, n] == "accSum"[qb, zb, n] + t, "accSum"[qb, zb, n] == "accSum"[qa, za, n] + t],
			Implies[w ra + w "accSum"[qb, zb, n] <= w rb + w "accSum"[qa, za, n] + t,
			Implies[w rb + w "accSum"[qa, za, n] <= w ra + w "accSum"[qb, zb, n] + t,
				And[w ra + w "accSum"[xb, zb, n] <= w rb + w "accSum"[xa, za, n] + (e n + 1) "accSum"[a, z0, n],
					w rb + w "accSum"[xa, za, n] <= w ra + w "accSum"[xb, zb, n] + (e n + 1) "accSum"[a, z0, n]]]]]]]]]]]]],
		{"Introduce"[w, g, e, xa, xb, qa, qb, a, za, zb, z0, ra, rb, t, n, h1, h2, hg, hq1, hq2, hs1, hs2, ht, hr1, hr2],
			"Have"[c1, "accSum"[qa, za, n] + "accSum"[xb, zb, n] <= "accSum"[qb, zb, n] + "accSum"[xa, za, n] + n g],
				"Exact"["fdpCut"[g, xa, xb, qa, qb, za, zb, n, hq1]],
			"Have"[c2, "accSum"[qb, zb, n] + "accSum"[xa, za, n] <= "accSum"[qa, za, n] + "accSum"[xb, zb, n] + n g],
				"Exact"["fdpCut"[g, xb, xa, qb, qa, zb, za, n, hq2]],
			"Have"[s1, "accSum"[qa, za, n] <= "accSum"[qb, zb, n] + "accSum"[a, z0, n]], "Exact"["fdpSize"[qa, qb, a, za, zb, z0, n, h1, hs1]],
			"Have"[s2, "accSum"[qb, zb, n] <= "accSum"[qa, za, n] + "accSum"[a, z0, n]], "Exact"["fdpSize"[qb, qa, a, zb, za, z0, n, h2, hs2]],
			"Have"[st, z0 <= "accSum"[a, z0, n]], "Exact"["fdpStart"[a, z0, n]],
			"Have"[ta, t <= "accSum"[a, z0, n]], "Cases"[ht], "Introduce"[eq], "LinearArithmetic", "Introduce"[eq], "LinearArithmetic",
			"Have"[se, z0 e <= "accSum"[a, z0, n] e], "Exact"["accScaling"[z0, "accSum"[a, z0, n], e, st]],
			"Have"[wg, w g <= "accSum"[a, z0, n] e], "LinearArithmetic",
			"Have"[ng, (w g) n <= ("accSum"[a, z0, n] e) n], "Exact"["accScaling"[w g, "accSum"[a, z0, n] e, n, wg]],
			"Have"[m1, ("accSum"[qa, za, n] + "accSum"[xb, zb, n]) w <= ("accSum"[qb, zb, n] + "accSum"[xa, za, n] + n g) w],
				"Exact"["accScaling"["accSum"[qa, za, n] + "accSum"[xb, zb, n], "accSum"[qb, zb, n] + "accSum"[xa, za, n] + n g, w, c1]],
			"Have"[m2, ("accSum"[qb, zb, n] + "accSum"[xa, za, n]) w <= ("accSum"[qa, za, n] + "accSum"[xb, zb, n] + n g) w],
				"Exact"["accScaling"["accSum"[qb, zb, n] + "accSum"[xa, za, n], "accSum"[qa, za, n] + "accSum"[xb, zb, n] + n g, w, c2]],
			"Constructor", "LinearArithmetic", "LinearArithmetic"}],
	(* the terms' computed values y[j] in place of the exact x[j], the first u in place of z; the other half by swapping *)
	theorem["fdpLanes",
		ForAll[{Typed[w, N0], Typed[v, N0], Typed[xa, N0 -> N0], Typed[xb, N0 -> N0], Typed[ya, N0 -> N0], Typed[yb, N0 -> N0], Typed[a, N0 -> N0],
				Typed[za, N0], Typed[zb, N0], Typed[ua, N0], Typed[ub, N0], Typed[z0, N0], Typed[n, N0]},
			Implies[w ua + w zb <= w ub + w za + v z0, Implies[below[j, n, w ya[j] + w xb[j] <= w yb[j] + w xa[j] + v a[j]],
				w "accSum"[ya, ua, n] + w "accSum"[xb, zb, n] <= w "accSum"[yb, ub, n] + w "accSum"[xa, za, n] + v "accSum"[a, z0, n]]]],
		{"Introduce"[w, v, xa, xb, ya, yb, a, za, zb, ua, ub, z0, n], "Induction"[n],
			"Introduce"[h0, h], "Change"[w ua + w zb <= w ub + w za + v z0], "Exact"[h0],
			"Introduce"[m, ih, h0, h],
			"Have"[hm, below[j, m, w ya[j] + w xb[j] <= w yb[j] + w xa[j] + v a[j]]], "Introduce"[j, hj], "Apply"[h], "LinearArithmetic",
			"Have"[im, w "accSum"[ya, ua, m] + w "accSum"[xb, zb, m] <= w "accSum"[yb, ub, m] + w "accSum"[xa, za, m] + v "accSum"[a, z0, m]], "Exact"[ih[h0, hm]],
			"Have"[t, w ya[m] + w xb[m] <= w yb[m] + w xa[m] + v a[m]], "Apply"[h], "LinearArithmetic",
			"Change"[w ("accSum"[ya, ua, m] + ya[m]) + w ("accSum"[xb, zb, m] + xb[m]) <=
				w ("accSum"[yb, ub, m] + yb[m]) + w ("accSum"[xa, za, m] + xa[m]) + v ("accSum"[a, z0, m] + a[m])],
			"LinearArithmetic"}],
	(* "fdpError" for the computed terms u and y[j], "fdpLanes" for what they stand for *)
	theorem["fdpLaneError",
		ForAll[{Typed[w, N0], Typed[g, N0], Typed[e, N0], Typed[v, N0], Typed[xa, N0 -> N0], Typed[xb, N0 -> N0], Typed[ya, N0 -> N0], Typed[yb, N0 -> N0],
				Typed[qa, N0 -> N0], Typed[qb, N0 -> N0], Typed[a, N0 -> N0], Typed[za, N0], Typed[zb, N0], Typed[ua, N0], Typed[ub, N0], Typed[z0, N0],
				Typed[ra, N0], Typed[rb, N0], Typed[t, N0], Typed[n, N0]},
			Implies[w ua + w zb <= w ub + w za + v z0, Implies[w ub + w za <= w ua + w zb + v z0,
			Implies[below[j, n, w ya[j] + w xb[j] <= w yb[j] + w xa[j] + v a[j]], Implies[below[j, n, w yb[j] + w xa[j] <= w ya[j] + w xb[j] + v a[j]],
			Implies[ua <= ub + z0, Implies[ub <= ua + z0, Implies[w g <= e z0,
			Implies[below[j, n, qa[j] + yb[j] <= qb[j] + ya[j] + g], Implies[below[j, n, qb[j] + ya[j] <= qa[j] + yb[j] + g],
			Implies[below[j, n, qa[j] <= qb[j] + a[j]], Implies[below[j, n, qb[j] <= qa[j] + a[j]],
			Implies[Or["accSum"[qa, ua, n] == "accSum"[qb, ub, n] + t, "accSum"[qb, ub, n] == "accSum"[qa, ua, n] + t],
			Implies[w ra + w "accSum"[qb, ub, n] <= w rb + w "accSum"[qa, ua, n] + t,
			Implies[w rb + w "accSum"[qa, ua, n] <= w ra + w "accSum"[qb, ub, n] + t,
				And[w ra + w "accSum"[xb, zb, n] <= w rb + w "accSum"[xa, za, n] + (e n + 1 + v) "accSum"[a, z0, n],
					w rb + w "accSum"[xa, za, n] <= w ra + w "accSum"[xb, zb, n] + (e n + 1 + v) "accSum"[a, z0, n]]]]]]]]]]]]]]]]],
		{"Introduce"[w, g, e, v, xa, xb, ya, yb, qa, qb, a, za, zb, ua, ub, z0, ra, rb, t, n, l1, l2, m1, m2, h1, h2, hg, hq1, hq2, hs1, hs2, ht, hr1, hr2],
			"Have"[d1, w "accSum"[ya, ua, n] + w "accSum"[xb, zb, n] <= w "accSum"[yb, ub, n] + w "accSum"[xa, za, n] + v "accSum"[a, z0, n]],
				"Exact"["fdpLanes"[w, v, xa, xb, ya, yb, a, za, zb, ua, ub, z0, n, l1, m1]],
			"Have"[d2, w "accSum"[yb, ub, n] + w "accSum"[xa, za, n] <= w "accSum"[ya, ua, n] + w "accSum"[xb, zb, n] + v "accSum"[a, z0, n]],
				"Exact"["fdpLanes"[w, v, xb, xa, yb, ya, a, zb, za, ub, ua, z0, n, l2, m2]],
			"Have"[both, And[w ra + w "accSum"[yb, ub, n] <= w rb + w "accSum"[ya, ua, n] + (e n + 1) "accSum"[a, z0, n],
					w rb + w "accSum"[ya, ua, n] <= w ra + w "accSum"[yb, ub, n] + (e n + 1) "accSum"[a, z0, n]]],
				"Exact"["fdpError"[w, g, e, ya, yb, qa, qb, a, ua, ub, z0, ra, rb, t, n, h1, h2, hg, hq1, hq2, hs1, hs2, ht, hr1, hr2]],
			"Cases"[both], "Introduce"[b1, b2],
			"Constructor", "LinearArithmetic", "LinearArithmetic"}],
	(* one step: c = ca - cb, of magnitude c0, computed for the exact s, |s| <= a0; the step adds products x, |x| <= b in
	   all, and returns r with w |r - (c + x)| <= v (c0 + b) by "fdpError"; the other half by swapping a and b *)
	theorem["fdpMerge",
		ForAll[{Typed[w, N0], Typed[v, N0], Typed[p, N0], Typed[q, N0], Typed[sa, N0], Typed[sb, N0], Typed[ca, N0], Typed[cb, N0], Typed[a0, N0],
				Typed[xa, N0], Typed[xb, N0], Typed[b, N0], Typed[ra, N0], Typed[rb, N0], Typed[c0, N0]},
			Implies[p <= q, Implies[sa <= sb + a0, Implies[sb <= sa + a0,
			Implies[p ca + p sb + p a0 <= p cb + p sa + q a0, Implies[p cb + p sa + p a0 <= p ca + p sb + q a0,
			Implies[Or[ca == cb + c0, cb == ca + c0],
			Implies[w ra + w cb + w xb <= w rb + w ca + w xa + v (c0 + b),
				(w p) ra + (w p) (sb + xb) + (w p) (a0 + b) <= (w p) rb + (w p) (sa + xa) + ((w + v) q) (a0 + b)]]]]]]]],
		{"Introduce"[w, v, p, q, sa, sb, ca, cb, a0, xa, xb, b, ra, rb, c0, hp, hs1, hs2, hi1, hi2, hc, hr],
			"Have"[ps1, sa p <= (sb + a0) p], "Exact"["accScaling"[sa, sb + a0, p, hs1]],
			"Have"[ps2, sb p <= (sa + a0) p], "Exact"["accScaling"[sb, sa + a0, p, hs2]],
			"Have"[pc, p c0 <= q a0],
				"Cases"[hc],
					"Introduce"[e], "Have"[pe, ca p == (cb + c0) p], "Rewrite"[e], "LinearArithmetic",
					"Introduce"[e], "Have"[pe, cb p == (ca + c0) p], "Rewrite"[e], "LinearArithmetic",
			"Have"[pr, (w ra + w cb + w xb) p <= (w rb + w ca + w xa + v (c0 + b)) p],
				"Exact"["accScaling"[w ra + w cb + w xb, w rb + w ca + w xa + v (c0 + b), p, hr]],
			"Have"[wi, (p ca + p sb + p a0) w <= (p cb + p sa + q a0) w], "Exact"["accScaling"[p ca + p sb + p a0, p cb + p sa + q a0, w, hi1]],
			"Have"[vc, (p c0) v <= (q a0) v], "Exact"["accScaling"[p c0, q a0, v, pc]],
			"Have"[pb, p (w b) <= q (w b)], "Exact"["accScaling"[p, q, w b, hp]],
			"Have"[pv, p (v b) <= q (v b)], "Exact"["accScaling"[p, q, v b, hp]],
			"LinearArithmetic"}],
	theorem["fdpPowerMonotone", ForAll[{Typed[w, N0], Typed[v, N0], Typed[k, N0]}, w^k <= (w + v)^k],
		{"Introduce"[w, v, k], "Induction"[k], "Decide",
			"Introduce"[j, ih], "Change"[w^j w <= (w + v)^j (w + v)],
			"Have"[s1, w^j w <= (w + v)^j w], "Exact"["accScaling"[w^j, (w + v)^j, w, ih]],
			"Have"[z, 0 <= (w + v)^j v], "LinearArithmetic",
			"LinearArithmetic"}],
	(* k steps from an exact start z, |z| <= z0: step j adds products of exact sum x[j] and summed magnitude b[j] to the
	   accumulator c[j], of magnitude c0[j] *)
	theorem["fdpRunning",
		ForAll[{Typed[w, N0], Typed[v, N0], Typed[xa, N0 -> N0], Typed[xb, N0 -> N0], Typed[b, N0 -> N0], Typed[ca, N0 -> N0], Typed[cb, N0 -> N0], Typed[c0, N0 -> N0],
				Typed[za, N0], Typed[zb, N0], Typed[z0, N0], Typed[k, N0]},
			Implies[za <= zb + z0, Implies[zb <= za + z0, Implies[ca[0] + zb <= cb[0] + za, Implies[cb[0] + za <= ca[0] + zb,
			Implies[below[j, k, xa[j] <= xb[j] + b[j]], Implies[below[j, k, xb[j] <= xa[j] + b[j]],
			Implies[below[j, k, Or[ca[j] == cb[j] + c0[j], cb[j] == ca[j] + c0[j]]],
			Implies[below[j, k, w ca[j + 1] + w cb[j] + w xb[j] <= w cb[j + 1] + w ca[j] + w xa[j] + v (c0[j] + b[j])],
			Implies[below[j, k, w cb[j + 1] + w ca[j] + w xa[j] <= w ca[j + 1] + w cb[j] + w xb[j] + v (c0[j] + b[j])],
				And[w^k ca[k] + w^k "accSum"[xb, zb, k] + w^k "accSum"[b, z0, k] <= w^k cb[k] + w^k "accSum"[xa, za, k] + (w + v)^k "accSum"[b, z0, k],
					And[w^k cb[k] + w^k "accSum"[xa, za, k] + w^k "accSum"[b, z0, k] <= w^k ca[k] + w^k "accSum"[xb, zb, k] + (w + v)^k "accSum"[b, z0, k],
						And["accSum"[xa, za, k] <= "accSum"[xb, zb, k] + "accSum"[b, z0, k],
							"accSum"[xb, zb, k] <= "accSum"[xa, za, k] + "accSum"[b, z0, k]]]]]]]]]]]]]],
		{"Introduce"[w, v, xa, xb, b, ca, cb, c0, za, zb, z0, k], "Induction"[k],
			"Introduce"[h1, h2, hz1, hz2, hx1, hx2, hc, hr1, hr2],
			"Change"[And[1 ca[0] + 1 zb + 1 z0 <= 1 cb[0] + 1 za + 1 z0, And[1 cb[0] + 1 za + 1 z0 <= 1 ca[0] + 1 zb + 1 z0, And[za <= zb + z0, zb <= za + z0]]]],
			"Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "LinearArithmetic",
			"Introduce"[m, ih, h1, h2, hz1, hz2, hx1, hx2, hc, hr1, hr2],
			"Have"[hx1m, below[j, m, xa[j] <= xb[j] + b[j]]], "Introduce"[j, hj], "Apply"[hx1], "LinearArithmetic",
			"Have"[hx2m, below[j, m, xb[j] <= xa[j] + b[j]]], "Introduce"[j, hj], "Apply"[hx2], "LinearArithmetic",
			"Have"[hcm, below[j, m, Or[ca[j] == cb[j] + c0[j], cb[j] == ca[j] + c0[j]]]], "Introduce"[j, hj], "Apply"[hc], "LinearArithmetic",
			"Have"[hr1m, below[j, m, w ca[j + 1] + w cb[j] + w xb[j] <= w cb[j + 1] + w ca[j] + w xa[j] + v (c0[j] + b[j])]], "Introduce"[j, hj], "Apply"[hr1], "LinearArithmetic",
			"Have"[hr2m, below[j, m, w cb[j + 1] + w ca[j] + w xa[j] <= w ca[j + 1] + w cb[j] + w xb[j] + v (c0[j] + b[j])]], "Introduce"[j, hj], "Apply"[hr2], "LinearArithmetic",
			"Have"[im, And[w^m ca[m] + w^m "accSum"[xb, zb, m] + w^m "accSum"[b, z0, m] <= w^m cb[m] + w^m "accSum"[xa, za, m] + (w + v)^m "accSum"[b, z0, m],
					And[w^m cb[m] + w^m "accSum"[xa, za, m] + w^m "accSum"[b, z0, m] <= w^m ca[m] + w^m "accSum"[xb, zb, m] + (w + v)^m "accSum"[b, z0, m],
						And["accSum"[xa, za, m] <= "accSum"[xb, zb, m] + "accSum"[b, z0, m],
							"accSum"[xb, zb, m] <= "accSum"[xa, za, m] + "accSum"[b, z0, m]]]]],
				"Exact"[ih[h1, h2, hz1, hz2, hx1m, hx2m, hcm, hr1m, hr2m]],
			"Cases"[im], "Introduce"[i1, r1], "Cases"[r1], "Introduce"[i2, r2], "Cases"[r2], "Introduce"[i3, i4],
			"Have"[xm1, xa[m] <= xb[m] + b[m]], "Apply"[hx1], "LinearArithmetic",
			"Have"[xm2, xb[m] <= xa[m] + b[m]], "Apply"[hx2], "LinearArithmetic",
			"Have"[cm, Or[ca[m] == cb[m] + c0[m], cb[m] == ca[m] + c0[m]]], "Apply"[hc], "LinearArithmetic",
			"Have"[cs, Or[cb[m] == ca[m] + c0[m], ca[m] == cb[m] + c0[m]]], "Cases"[cm], "Introduce"[e], "Exact"["orIntroductionRight"[e]], "Introduce"[e], "Exact"["orIntroductionLeft"[e]],
			"Have"[rm1, w ca[m + 1] + w cb[m] + w xb[m] <= w cb[m + 1] + w ca[m] + w xa[m] + v (c0[m] + b[m])], "Apply"[hr1], "LinearArithmetic",
			"Have"[rm2, w cb[m + 1] + w ca[m] + w xa[m] <= w ca[m + 1] + w cb[m] + w xb[m] + v (c0[m] + b[m])], "Apply"[hr2], "LinearArithmetic",
			"Have"[mono, w^m <= (w + v)^m], "Exact"["fdpPowerMonotone"[w, v, m]],
			"Have"[up, (w w^m) ca[m + 1] + (w w^m) ("accSum"[xb, zb, m] + xb[m]) + (w w^m) ("accSum"[b, z0, m] + b[m])
					<= (w w^m) cb[m + 1] + (w w^m) ("accSum"[xa, za, m] + xa[m]) + ((w + v) (w + v)^m) ("accSum"[b, z0, m] + b[m])],
				"Exact"["fdpMerge"[w, v, w^m, (w + v)^m, "accSum"[xa, za, m], "accSum"[xb, zb, m], ca[m], cb[m], "accSum"[b, z0, m],
					xa[m], xb[m], b[m], ca[m + 1], cb[m + 1], c0[m], mono, i3, i4, i1, i2, cm, rm1]],
			"Have"[lo, (w w^m) cb[m + 1] + (w w^m) ("accSum"[xa, za, m] + xa[m]) + (w w^m) ("accSum"[b, z0, m] + b[m])
					<= (w w^m) ca[m + 1] + (w w^m) ("accSum"[xb, zb, m] + xb[m]) + ((w + v) (w + v)^m) ("accSum"[b, z0, m] + b[m])],
				"Exact"["fdpMerge"[w, v, w^m, (w + v)^m, "accSum"[xb, zb, m], "accSum"[xa, za, m], cb[m], ca[m], "accSum"[b, z0, m],
					xb[m], xa[m], b[m], cb[m + 1], ca[m + 1], c0[m], mono, i4, i3, i2, i1, cs, rm2]],
			"Change"[And[(w^m w) ca[m + 1] + (w^m w) ("accSum"[xb, zb, m] + xb[m]) + (w^m w) ("accSum"[b, z0, m] + b[m])
						<= (w^m w) cb[m + 1] + (w^m w) ("accSum"[xa, za, m] + xa[m]) + ((w + v)^m (w + v)) ("accSum"[b, z0, m] + b[m]),
					And[(w^m w) cb[m + 1] + (w^m w) ("accSum"[xa, za, m] + xa[m]) + (w^m w) ("accSum"[b, z0, m] + b[m])
						<= (w^m w) ca[m + 1] + (w^m w) ("accSum"[xb, zb, m] + xb[m]) + ((w + v)^m (w + v)) ("accSum"[b, z0, m] + b[m]),
						And["accSum"[xa, za, m] + xa[m] <= "accSum"[xb, zb, m] + xb[m] + ("accSum"[b, z0, m] + b[m]),
							"accSum"[xb, zb, m] + xb[m] <= "accSum"[xa, za, m] + xa[m] + ("accSum"[b, z0, m] + b[m])]]]],
			"Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "LinearArithmetic"}]
}] /. {N0 -> NonNegativeIntegers, below[j_, k_, p_] :> ForAll[{Typed[j, NonNegativeIntegers]}, Implies[j < k, p]]}];

(* each theorem in turn, a failed one left out and reported: {name, outcome, seconds} *)
FusedDotProductReport[environment_] := Module[{env = environment, rows = {}},
	Do[
		Module[{t, next},
			{t, next} = AbsoluteTiming[addDeclaration[env, declaration]];
			AppendTo[rows, {First[declaration], If[FailureQ[next], next, "Proved"], Round[t, 0.01]}];
			If[! FailureQ[next], env = next]
		],
		{declaration, $declarations}];
	<|"Rows" -> rows, "Environment" -> env|>
]

End[]
EndPackage[]
