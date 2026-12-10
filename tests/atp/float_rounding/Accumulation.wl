(* ::Package:: *)

(* Accumulation.wl: the rounding error of a sum, every addition rounded to nearest, as TypeTheory theorems over the
   natural numbers.  With u = 1/w the unit roundoff (w = 2^24 for f32) the standard model of one addition is
   w |c - (c1 + c2)| <= |c1 + c2|, which SmallFloats.wl proves of every format ("floatStandardModelAbove" with
   2^(m+1) = w).  A sum of depth d, each term reaching the result through at most d roundings, then has

     w^d |c - s| <= ((w + 1)^d - w^d) A,   so   (w - d) |c - s| <= d A,

   s the exact sum, c the computed one and A the sum of the terms' magnitudes: Higham's gamma(d) = d u / (1 - d u).
   A signed value is a difference of two naturals, x = xa - xb, as TypeTheory builds the integers, so |x| <= M is the
   pair xa <= xb + M, xb <= xa + M, and the arithmetic tactics, which decide the naturals, apply.  The invariant at
   depth d, with p = w^d and q = (w + 1)^d, is the pair

     p ca + p sb + p A <= p cb + p sa + q A     and the same with a and b swapped,

   that is p |c - s| <= (q - p) A.

     "accMergeUpper", "accMergeLower"   one rounded addition c of c1 and c2, each at depth d with p and q, is at
                                        depth d + 1, with w p and (w + 1) q, the magnitudes adding
     "accDeepen"                        a value at depth d is at every greater depth
     "accGammaPower"                    w (w + 1)^n <= w^(n + 1) + n (w + 1)^n, so (w - n) (w + 1)^n <= w^(n + 1)
     "accGamma"                         at depth n, with w = n + v: v |c - s| <= n A
     "accRunningSum"                    a running sum whose start and terms are at depth e is at depth e + n after
                                        n additions: e = 0 for exact values, e = 1 for rounded products

   An exact value is at depth 0 and a rounded one at depth 1 (the standard model itself), so the merge and the
   deepening are the steps of an induction on any summation tree: a tree whose leaves reach its root through at most
   d roundings is at depth d, which "accRunningSum" carries out for the running sum.  A sum of n terms from its first
   is at depth n - 1, a dot product of n terms at depth n.  tests/atp/probe_sum_error.c checks thvm's SUM and matmul
   kernels against the bound on the CPU; docs/research/rounding.md.  Usage, with TypeTheory loaded:

     AccumulationReport[] *)

BeginPackage["Accumulation`", {"WolframInstitute`TypeTheory`"}]

AccumulationReport::usage = "AccumulationReport[] declares each accumulation definition and theorem in turn on TypeTheoryEnvironment[\"Integers\"] and gives <|\"Rows\" -> {{name, outcome, seconds}, ...}, \"Environment\" -> env|>, a theorem that fails reported and left out."

Begin["`Private`"]

SetAttributes[theorem, HoldAll]

addDeclaration[failure_Failure, _] := failure
addDeclaration[environment_, theorem[name_, statement_, tactics_List]] :=
	Replace[TypeTheoryProof[statement, environment, tactics], {
		p_TypeTheoryProof /; p["Goals"] === {} :> TypeTheoryEnvironment[environment, {TypeTheoryTheorem[name, p]}],
		other_ :> Failure["NotProved", <|"Theorem" -> name, "Result" -> other|>]
	}]
addDeclaration[environment_, declaration_] := TypeTheoryEnvironment[environment, {declaration}]

declarationName[theorem[name_, __]] := name
declarationName[TypeTheoryDefinition[name_, __]] := name

(* the declarations stay held until N0 and below are replaced: N0 abbreviates the natural numbers and below[j, k, p]
   says that every j < k satisfies p *)
$declarations = ReleaseHold[Hold[{
	theorem["accScaling", ForAll[{Typed[a, N0], Typed[b, N0], Typed[p, N0]}, Implies[a <= b, a p <= b p]],
		{"Introduce"[a, b, p, h], "Have"[z, 0 <= p], "LinearArithmetic", "NonlinearArithmetic"}],
	theorem["accPowerPositive", ForAll[{Typed[w, N0], Typed[k, N0]}, Implies[1 <= w, 1 <= w^k]],
		{"Introduce"[w, k, h], "Induction"[k], "Decide",
			"Introduce"[j, ih], "Change"[1 <= w^j w],
			"Have"[s, 1 w <= w^j w], "Exact"["accScaling"[1, w^j, w, ih]],
			"LinearArithmetic"}],
	theorem["accPowerMonotone", ForAll[{Typed[w, N0], Typed[k, N0]}, w^k <= (w + 1)^k],
		{"Introduce"[w, k], "Induction"[k], "Decide",
			"Introduce"[j, ih], "Change"[w^j w <= (w + 1)^j (w + 1)],
			"Have"[s1, w^j w <= (w + 1)^j w], "Exact"["accScaling"[w^j, (w + 1)^j, w, ih]],
			"Have"[z, 0 <= (w + 1)^j], "LinearArithmetic",
			"LinearArithmetic"}],
	(* (1 + u)^n - 1 <= n u / (1 - n u), multiplied out: w (w + 1)^n <= w^(n + 1) + n (w + 1)^n *)
	theorem["accGammaPower", ForAll[{Typed[w, N0], Typed[n, N0]}, w (w + 1)^n <= w^n w + n (w + 1)^n],
		{"Introduce"[w, n], "Induction"[n], "Change"[w 1 <= 1 w + 0 1], "LinearArithmetic",
			"Introduce"[j, ih], "Change"[w ((w + 1)^j (w + 1)) <= (w^j w) w + (j + 1) ((w + 1)^j (w + 1))],
			"Have"[s, (w ((w + 1)^j)) (w + 1) <= (w^j w + j (w + 1)^j) (w + 1)], "Exact"["accScaling"[w (w + 1)^j, w^j w + j (w + 1)^j, w + 1, ih]],
			"Have"[m, w^j w <= (w + 1)^j (w + 1)], "Exact"["accPowerMonotone"[w, j + 1]],
			"NonlinearArithmetic"}],
	(* one rounded addition: c1 = ca1 - cb1 computed for the exact s1 = sa1 - sb1 with |s1| <= a1, the same for c2, both
	   at depth d (p and q); c = ca - cb is c1 + c2 rounded, t its magnitude and w |c - (c1 + c2)| <= t *)
	theorem["accMergeUpper",
		ForAll[{Typed[w, N0], Typed[p, N0], Typed[q, N0],
				Typed[sa1, N0], Typed[sb1, N0], Typed[ca1, N0], Typed[cb1, N0], Typed[a1, N0],
				Typed[sa2, N0], Typed[sb2, N0], Typed[ca2, N0], Typed[cb2, N0], Typed[a2, N0],
				Typed[ca, N0], Typed[cb, N0], Typed[t, N0]},
			Implies[sa1 <= sb1 + a1, Implies[sb1 <= sa1 + a1, Implies[sa2 <= sb2 + a2, Implies[sb2 <= sa2 + a2,
			Implies[p ca1 + p sb1 + p a1 <= p cb1 + p sa1 + q a1, Implies[p cb1 + p sa1 + p a1 <= p ca1 + p sb1 + q a1,
			Implies[p ca2 + p sb2 + p a2 <= p cb2 + p sa2 + q a2, Implies[p cb2 + p sa2 + p a2 <= p ca2 + p sb2 + q a2,
			Implies[Or[ca1 + ca2 == cb1 + cb2 + t, cb1 + cb2 == ca1 + ca2 + t],
			Implies[w ca + w cb1 + w cb2 <= w cb + w ca1 + w ca2 + t, Implies[w cb + w ca1 + w ca2 <= w ca + w cb1 + w cb2 + t,
				(w p) ca + (w p) (sb1 + sb2) + (w p) (a1 + a2) <= (w p) cb + (w p) (sa1 + sa2) + ((w + 1) q) (a1 + a2)]]]]]]]]]]]],
		{"Introduce"[w, p, q, sa1, sb1, ca1, cb1, a1, sa2, sb2, ca2, cb2, a2, ca, cb, t, hs1, hs1b, hs2, hs2b, hi1, hi1b, hi2, hi2b, ht, hr, hrb],
			"Have"[pr, (w ca + w cb1 + w cb2) p <= (w cb + w ca1 + w ca2 + t) p], "Exact"["accScaling"[w ca + w cb1 + w cb2, w cb + w ca1 + w ca2 + t, p, hr]],
			"Have"[wi1, (p ca1 + p sb1 + p a1) w <= (p cb1 + p sa1 + q a1) w], "Exact"["accScaling"[p ca1 + p sb1 + p a1, p cb1 + p sa1 + q a1, w, hi1]],
			"Have"[wi2, (p ca2 + p sb2 + p a2) w <= (p cb2 + p sa2 + q a2) w], "Exact"["accScaling"[p ca2 + p sb2 + p a2, p cb2 + p sa2 + q a2, w, hi2]],
			"Have"[ps1, sa1 p <= (sb1 + a1) p], "Exact"["accScaling"[sa1, sb1 + a1, p, hs1]],
			"Have"[ps1b, sb1 p <= (sa1 + a1) p], "Exact"["accScaling"[sb1, sa1 + a1, p, hs1b]],
			"Have"[ps2, sa2 p <= (sb2 + a2) p], "Exact"["accScaling"[sa2, sb2 + a2, p, hs2]],
			"Have"[ps2b, sb2 p <= (sa2 + a2) p], "Exact"["accScaling"[sb2, sa2 + a2, p, hs2b]],
			"Have"[pt, p t <= q a1 + q a2],
				"Cases"[ht],
					"Introduce"[e], "Have"[pe, (ca1 + ca2) p == (cb1 + cb2 + t) p], "Rewrite"[e], "LinearArithmetic",
					"Introduce"[e], "Have"[pe, (cb1 + cb2) p == (ca1 + ca2 + t) p], "Rewrite"[e], "LinearArithmetic",
			"LinearArithmetic"}],
	theorem["accMergeLower",
		ForAll[{Typed[w, N0], Typed[p, N0], Typed[q, N0],
				Typed[sa1, N0], Typed[sb1, N0], Typed[ca1, N0], Typed[cb1, N0], Typed[a1, N0],
				Typed[sa2, N0], Typed[sb2, N0], Typed[ca2, N0], Typed[cb2, N0], Typed[a2, N0],
				Typed[ca, N0], Typed[cb, N0], Typed[t, N0]},
			Implies[sa1 <= sb1 + a1, Implies[sb1 <= sa1 + a1, Implies[sa2 <= sb2 + a2, Implies[sb2 <= sa2 + a2,
			Implies[p ca1 + p sb1 + p a1 <= p cb1 + p sa1 + q a1, Implies[p cb1 + p sa1 + p a1 <= p ca1 + p sb1 + q a1,
			Implies[p ca2 + p sb2 + p a2 <= p cb2 + p sa2 + q a2, Implies[p cb2 + p sa2 + p a2 <= p ca2 + p sb2 + q a2,
			Implies[Or[ca1 + ca2 == cb1 + cb2 + t, cb1 + cb2 == ca1 + ca2 + t],
			Implies[w ca + w cb1 + w cb2 <= w cb + w ca1 + w ca2 + t, Implies[w cb + w ca1 + w ca2 <= w ca + w cb1 + w cb2 + t,
				(w p) cb + (w p) (sa1 + sa2) + (w p) (a1 + a2) <= (w p) ca + (w p) (sb1 + sb2) + ((w + 1) q) (a1 + a2)]]]]]]]]]]]],
		{"Introduce"[w, p, q, sa1, sb1, ca1, cb1, a1, sa2, sb2, ca2, cb2, a2, ca, cb, t, hs1, hs1b, hs2, hs2b, hi1, hi1b, hi2, hi2b, ht, hr, hrb],
			"Have"[pr, (w cb + w ca1 + w ca2) p <= (w ca + w cb1 + w cb2 + t) p], "Exact"["accScaling"[w cb + w ca1 + w ca2, w ca + w cb1 + w cb2 + t, p, hrb]],
			"Have"[wi1, (p cb1 + p sa1 + p a1) w <= (p ca1 + p sb1 + q a1) w], "Exact"["accScaling"[p cb1 + p sa1 + p a1, p ca1 + p sb1 + q a1, w, hi1b]],
			"Have"[wi2, (p cb2 + p sa2 + p a2) w <= (p ca2 + p sb2 + q a2) w], "Exact"["accScaling"[p cb2 + p sa2 + p a2, p ca2 + p sb2 + q a2, w, hi2b]],
			"Have"[ps1, sa1 p <= (sb1 + a1) p], "Exact"["accScaling"[sa1, sb1 + a1, p, hs1]],
			"Have"[ps1b, sb1 p <= (sa1 + a1) p], "Exact"["accScaling"[sb1, sa1 + a1, p, hs1b]],
			"Have"[ps2, sa2 p <= (sb2 + a2) p], "Exact"["accScaling"[sa2, sb2 + a2, p, hs2]],
			"Have"[ps2b, sb2 p <= (sa2 + a2) p], "Exact"["accScaling"[sb2, sa2 + a2, p, hs2b]],
			"Have"[pt, p t <= q a1 + q a2],
				"Cases"[ht],
					"Introduce"[e], "Have"[pe, (ca1 + ca2) p == (cb1 + cb2 + t) p], "Rewrite"[e], "LinearArithmetic",
					"Introduce"[e], "Have"[pe, (cb1 + cb2) p == (ca1 + ca2 + t) p], "Rewrite"[e], "LinearArithmetic",
			"LinearArithmetic"}],
	(* depth d to a greater depth, p and q multiplied by r = w^k and s = (w + 1)^k *)
	theorem["accDeepen", ForAll[{Typed[p, N0], Typed[q, N0], Typed[r, N0], Typed[s, N0], Typed[ca, N0], Typed[cb, N0], Typed[sa, N0], Typed[sb, N0], Typed[a, N0]},
			Implies[r <= s, Implies[p ca + p sb + p a <= p cb + p sa + q a, (p r) ca + (p r) sb + (p r) a <= (p r) cb + (p r) sa + (q s) a]]],
		{"Introduce"[p, q, r, s, ca, cb, sa, sb, a, h1, h2],
			"Have"[m, (p ca + p sb + p a) r <= (p cb + p sa + q a) r], "Exact"["accScaling"[p ca + p sb + p a, p cb + p sa + q a, r, h2]],
			"Have"[n, r (q a) <= s (q a)], "Exact"["accScaling"[r, s, q a, h1]],
			"LinearArithmetic"}],
	(* p x <= p y with p >= 1 cancelled *)
	theorem["accCancel", ForAll[{Typed[p, N0], Typed[x, N0], Typed[y, N0]}, Implies[1 <= p, Implies[p x <= p y, x <= y]]],
		{"Introduce"[p, x, y, h1, h2],
			"Have"[o, Or[x <= y, y < x]], "Exact"["lessEqualTotality"[x, y]],
			"Cases"[o],
				"Introduce"[l], "Exact"[l],
				"Introduce"[l], "Have"[l1, y + 1 <= x], "LinearArithmetic",
				"Have"[m, (y + 1) p <= x p], "Exact"["accScaling"[y + 1, x, p, l1]],
				"LinearArithmetic"}],
	(* gamma: at depth n, with w = n + v >= 1, v |c - s| <= n A; the other half by swapping a and b *)
	theorem["accGamma", ForAll[{Typed[n, N0], Typed[v, N0], Typed[ca, N0], Typed[cb, N0], Typed[sa, N0], Typed[sb, N0], Typed[a, N0]},
			Implies[1 <= n + v,
				Implies[(n + v)^n ca + (n + v)^n sb + (n + v)^n a <= (n + v)^n cb + (n + v)^n sa + (n + v + 1)^n a,
					v ca + v sb <= v cb + v sa + n a]]],
		{"Introduce"[n, v, ca, cb, sa, sb, a, hw, h],
			"Have"[g, (n + v) (n + v + 1)^n <= (n + v)^n (n + v) + n (n + v + 1)^n], "Exact"["accGammaPower"[n + v, n]],
			"Have"[g2, v (n + v + 1)^n <= v (n + v)^n + n (n + v)^n], "LinearArithmetic",
			"Have"[ga, (v (n + v + 1)^n) a <= (v (n + v)^n + n (n + v)^n) a], "Exact"["accScaling"[v (n + v + 1)^n, v (n + v)^n + n (n + v)^n, a, g2]],
			"Have"[m, ((n + v)^n ca + (n + v)^n sb + (n + v)^n a) v <= ((n + v)^n cb + (n + v)^n sa + (n + v + 1)^n a) v],
				"Exact"["accScaling"[(n + v)^n ca + (n + v)^n sb + (n + v)^n a, (n + v)^n cb + (n + v)^n sa + (n + v + 1)^n a, v, h]],
			"Have"[c, (n + v)^n (v ca + v sb) <= (n + v)^n (v cb + v sa + n a)], "LinearArithmetic",
			"Exact"["accCancel"[(n + v)^n, v ca + v sb, v cb + v sa + n a, "accPowerPositive"[n + v, n, hw], c]]}],
	(* z + f[0] + ... + f[k - 1] *)
	TypeTheoryDefinition["accSum", Typed[
		Function[{Typed[f, N0 -> N0], Typed[z, N0], Typed[k, N0]},
			InductiveRecursor[N0][Function[{Typed[i, N0]}, N0], z, Function[{Typed[j, N0], Typed[r, N0]}, r + f[j]], k]],
		(N0 -> N0) -> N0 -> N0 -> N0]],
	(* the running sum: c[0] approximates z, |z| <= z0, and c[j + 1] is the rounding of c[j] + y[j], y[j] approximating
	   x[j], |x[j]| <= a[j], t[j] the magnitude of c[j] + y[j].  If c[0] and every y[j] satisfy the invariant with r and s
	   in place of p and q (exact values with r = s = 1, rounded products with r = w and s = w + 1), then after n
	   additions c[n] satisfies it with w^n r and (w + 1)^n s, and the exact sum is within the summed magnitudes *)
	theorem["accRunningSum",
		ForAll[{Typed[w, N0], Typed[r, N0], Typed[s, N0], Typed[xa, N0 -> N0], Typed[xb, N0 -> N0], Typed[ya, N0 -> N0], Typed[yb, N0 -> N0],
				Typed[a, N0 -> N0], Typed[ca, N0 -> N0], Typed[cb, N0 -> N0], Typed[t, N0 -> N0], Typed[za, N0], Typed[zb, N0], Typed[z0, N0], Typed[n, N0]},
			Implies[za <= zb + z0, Implies[zb <= za + z0,
			Implies[r ca[0] + r zb + r z0 <= r cb[0] + r za + s z0, Implies[r cb[0] + r za + r z0 <= r ca[0] + r zb + s z0,
			Implies[below[j, n, xa[j] <= xb[j] + a[j]], Implies[below[j, n, xb[j] <= xa[j] + a[j]],
			Implies[below[j, n, r ya[j] + r xb[j] + r a[j] <= r yb[j] + r xa[j] + s a[j]],
			Implies[below[j, n, r yb[j] + r xa[j] + r a[j] <= r ya[j] + r xb[j] + s a[j]],
			Implies[below[j, n, Or[ca[j] + ya[j] == cb[j] + yb[j] + t[j], cb[j] + yb[j] == ca[j] + ya[j] + t[j]]],
			Implies[below[j, n, w ca[j + 1] + w cb[j] + w yb[j] <= w cb[j + 1] + w ca[j] + w ya[j] + t[j]],
			Implies[below[j, n, w cb[j + 1] + w ca[j] + w ya[j] <= w ca[j + 1] + w cb[j] + w yb[j] + t[j]],
				And[(w^n r) ca[n] + (w^n r) "accSum"[xb, zb, n] + (w^n r) "accSum"[a, z0, n] <= (w^n r) cb[n] + (w^n r) "accSum"[xa, za, n] + ((w + 1)^n s) "accSum"[a, z0, n],
					And[(w^n r) cb[n] + (w^n r) "accSum"[xa, za, n] + (w^n r) "accSum"[a, z0, n] <= (w^n r) ca[n] + (w^n r) "accSum"[xb, zb, n] + ((w + 1)^n s) "accSum"[a, z0, n],
						And["accSum"[xa, za, n] <= "accSum"[xb, zb, n] + "accSum"[a, z0, n],
							"accSum"[xb, zb, n] <= "accSum"[xa, za, n] + "accSum"[a, z0, n]]]]]]]]]]]]]]]],
		{"Introduce"[w, r, s, xa, xb, ya, yb, a, ca, cb, t, za, zb, z0, n], "Induction"[n],
			"Introduce"[h1, h2, hc1, hc2, hx1, hx2, hy1, hy2, ht, hr1, hr2],
			"Change"[And[(1 r) ca[0] + (1 r) zb + (1 r) z0 <= (1 r) cb[0] + (1 r) za + (1 s) z0,
				And[(1 r) cb[0] + (1 r) za + (1 r) z0 <= (1 r) ca[0] + (1 r) zb + (1 s) z0, And[za <= zb + z0, zb <= za + z0]]]],
			"Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "LinearArithmetic",
			"Introduce"[m, ih, h1, h2, hc1, hc2, hx1, hx2, hy1, hy2, ht, hr1, hr2],
			"Have"[hx1m, below[j, m, xa[j] <= xb[j] + a[j]]], "Introduce"[j, hj], "Apply"[hx1], "LinearArithmetic",
			"Have"[hx2m, below[j, m, xb[j] <= xa[j] + a[j]]], "Introduce"[j, hj], "Apply"[hx2], "LinearArithmetic",
			"Have"[hy1m, below[j, m, r ya[j] + r xb[j] + r a[j] <= r yb[j] + r xa[j] + s a[j]]], "Introduce"[j, hj], "Apply"[hy1], "LinearArithmetic",
			"Have"[hy2m, below[j, m, r yb[j] + r xa[j] + r a[j] <= r ya[j] + r xb[j] + s a[j]]], "Introduce"[j, hj], "Apply"[hy2], "LinearArithmetic",
			"Have"[htm, below[j, m, Or[ca[j] + ya[j] == cb[j] + yb[j] + t[j], cb[j] + yb[j] == ca[j] + ya[j] + t[j]]]], "Introduce"[j, hj], "Apply"[ht], "LinearArithmetic",
			"Have"[hr1m, below[j, m, w ca[j + 1] + w cb[j] + w yb[j] <= w cb[j + 1] + w ca[j] + w ya[j] + t[j]]], "Introduce"[j, hj], "Apply"[hr1], "LinearArithmetic",
			"Have"[hr2m, below[j, m, w cb[j + 1] + w ca[j] + w ya[j] <= w ca[j + 1] + w cb[j] + w yb[j] + t[j]]], "Introduce"[j, hj], "Apply"[hr2], "LinearArithmetic",
			"Have"[im, And[(w^m r) ca[m] + (w^m r) "accSum"[xb, zb, m] + (w^m r) "accSum"[a, z0, m] <= (w^m r) cb[m] + (w^m r) "accSum"[xa, za, m] + ((w + 1)^m s) "accSum"[a, z0, m],
					And[(w^m r) cb[m] + (w^m r) "accSum"[xa, za, m] + (w^m r) "accSum"[a, z0, m] <= (w^m r) ca[m] + (w^m r) "accSum"[xb, zb, m] + ((w + 1)^m s) "accSum"[a, z0, m],
						And["accSum"[xa, za, m] <= "accSum"[xb, zb, m] + "accSum"[a, z0, m],
							"accSum"[xb, zb, m] <= "accSum"[xa, za, m] + "accSum"[a, z0, m]]]]],
				"Exact"[ih[h1, h2, hc1, hc2, hx1m, hx2m, hy1m, hy2m, htm, hr1m, hr2m]],
			"Cases"[im], "Introduce"[i1, r1], "Cases"[r1], "Introduce"[i2, r2], "Cases"[r2], "Introduce"[i3, i4],
			"Have"[xm1, xa[m] <= xb[m] + a[m]], "Apply"[hx1], "LinearArithmetic",
			"Have"[xm2, xb[m] <= xa[m] + a[m]], "Apply"[hx2], "LinearArithmetic",
			"Have"[ym1, r ya[m] + r xb[m] + r a[m] <= r yb[m] + r xa[m] + s a[m]], "Apply"[hy1], "LinearArithmetic",
			"Have"[ym2, r yb[m] + r xa[m] + r a[m] <= r ya[m] + r xb[m] + s a[m]], "Apply"[hy2], "LinearArithmetic",
			"Have"[tm, Or[ca[m] + ya[m] == cb[m] + yb[m] + t[m], cb[m] + yb[m] == ca[m] + ya[m] + t[m]]], "Apply"[ht], "LinearArithmetic",
			"Have"[rm1, w ca[m + 1] + w cb[m] + w yb[m] <= w cb[m + 1] + w ca[m] + w ya[m] + t[m]], "Apply"[hr1], "LinearArithmetic",
			"Have"[rm2, w cb[m + 1] + w ca[m] + w ya[m] <= w ca[m + 1] + w cb[m] + w yb[m] + t[m]], "Apply"[hr2], "LinearArithmetic",
			"Have"[mono, w^m <= (w + 1)^m], "Exact"["accPowerMonotone"[w, m]],
			(* the term y[m], deepened to the depth of c[m] *)
			"Have"[d1, (w^m r) ya[m] + (w^m r) xb[m] + (w^m r) a[m] <= (w^m r) yb[m] + (w^m r) xa[m] + ((w + 1)^m s) a[m]],
				"Have"[e1, (r w^m) ya[m] + (r w^m) xb[m] + (r w^m) a[m] <= (r w^m) yb[m] + (r w^m) xa[m] + (s (w + 1)^m) a[m]],
					"Exact"["accDeepen"[r, s, w^m, (w + 1)^m, ya[m], yb[m], xa[m], xb[m], a[m], mono, ym1]],
				"LinearArithmetic",
			"Have"[d2, (w^m r) yb[m] + (w^m r) xa[m] + (w^m r) a[m] <= (w^m r) ya[m] + (w^m r) xb[m] + ((w + 1)^m s) a[m]],
				"Have"[e2, (r w^m) yb[m] + (r w^m) xa[m] + (r w^m) a[m] <= (r w^m) ya[m] + (r w^m) xb[m] + (s (w + 1)^m) a[m]],
					"Exact"["accDeepen"[r, s, w^m, (w + 1)^m, yb[m], ya[m], xb[m], xa[m], a[m], mono, ym2]],
				"LinearArithmetic",
			"Have"[up, (w (w^m r)) ca[m + 1] + (w (w^m r)) ("accSum"[xb, zb, m] + xb[m]) + (w (w^m r)) ("accSum"[a, z0, m] + a[m])
					<= (w (w^m r)) cb[m + 1] + (w (w^m r)) ("accSum"[xa, za, m] + xa[m]) + ((w + 1) ((w + 1)^m s)) ("accSum"[a, z0, m] + a[m])],
				"Exact"["accMergeUpper"[w, w^m r, (w + 1)^m s, "accSum"[xa, za, m], "accSum"[xb, zb, m], ca[m], cb[m], "accSum"[a, z0, m],
					xa[m], xb[m], ya[m], yb[m], a[m], ca[m + 1], cb[m + 1], t[m], i3, i4, xm1, xm2, i1, i2, d1, d2, tm, rm1, rm2]],
			"Have"[lo, (w (w^m r)) cb[m + 1] + (w (w^m r)) ("accSum"[xa, za, m] + xa[m]) + (w (w^m r)) ("accSum"[a, z0, m] + a[m])
					<= (w (w^m r)) ca[m + 1] + (w (w^m r)) ("accSum"[xb, zb, m] + xb[m]) + ((w + 1) ((w + 1)^m s)) ("accSum"[a, z0, m] + a[m])],
				"Exact"["accMergeLower"[w, w^m r, (w + 1)^m s, "accSum"[xa, za, m], "accSum"[xb, zb, m], ca[m], cb[m], "accSum"[a, z0, m],
					xa[m], xb[m], ya[m], yb[m], a[m], ca[m + 1], cb[m + 1], t[m], i3, i4, xm1, xm2, i1, i2, d1, d2, tm, rm1, rm2]],
			"Change"[And[((w^m w) r) ca[m + 1] + ((w^m w) r) ("accSum"[xb, zb, m] + xb[m]) + ((w^m w) r) ("accSum"[a, z0, m] + a[m])
						<= ((w^m w) r) cb[m + 1] + ((w^m w) r) ("accSum"[xa, za, m] + xa[m]) + (((w + 1)^m (w + 1)) s) ("accSum"[a, z0, m] + a[m]),
					And[((w^m w) r) cb[m + 1] + ((w^m w) r) ("accSum"[xa, za, m] + xa[m]) + ((w^m w) r) ("accSum"[a, z0, m] + a[m])
						<= ((w^m w) r) ca[m + 1] + ((w^m w) r) ("accSum"[xb, zb, m] + xb[m]) + (((w + 1)^m (w + 1)) s) ("accSum"[a, z0, m] + a[m]),
						And["accSum"[xa, za, m] + xa[m] <= "accSum"[xb, zb, m] + xb[m] + ("accSum"[a, z0, m] + a[m]),
							"accSum"[xb, zb, m] + xb[m] <= "accSum"[xa, za, m] + xa[m] + ("accSum"[a, z0, m] + a[m])]]]],
			"Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "Constructor", "LinearArithmetic", "LinearArithmetic"}]
}] /. {N0 -> NonNegativeIntegers, below[j_, k_, p_] :> ForAll[{Typed[j, NonNegativeIntegers]}, Implies[j < k, p]]}];

(* each declaration in turn, a failed theorem left out and reported: {name, outcome, seconds} *)
AccumulationReport[] := Module[{env = TypeTheoryEnvironment["Integers"], rows = {}},
	Do[
		Module[{t, next},
			{t, next} = AbsoluteTiming[addDeclaration[env, declaration]];
			AppendTo[rows, {declarationName[declaration], If[FailureQ[next], next, "Proved"], Round[t, 0.01]}];
			If[! FailureQ[next], env = next]
		],
		{declaration, $declarations}];
	<|"Rows" -> rows, "Environment" -> env|>
]

End[]
EndPackage[]
