// fedp_contract: what Vortex's fused dot product must return, d = c + sum of a[i] b[i] over N words, written from
// sections 2.2 and 3.2 of docs/designs/tensor_core_fused_dot_product_unit.md and not from the RTL, but for one point the
// document leaves open (fedp_lane8).  FMT is Vortex's code of the factors: 2 FP16, 3 BF16, 4 FP8 (E4M3), 5 BF8 (E5M2),
// 17 INT8, 18 UINT8.
//
// Integers: exact modulo 2^32.  Floats: one term per 16 bits of a and b, and c.  A term is (-1)^s m 2^(e - A): m has A
// fraction bits, e is the exponent its fields name, 1 standing for a zero field.  Every term is cut A bits below the
// largest e, the cut terms are added exactly and the sum is rounded once.
module fedp_contract #(parameter N = 2, parameter FMT = 2, parameter A = 24, parameter ONES = 0) (
    input  logic [32*N-1:0] a, b,
    input  logic [31:0]     c,
    input  logic [4*N-1:0]  on,   // per byte, a 16-bit factor by its low one; 0: the product is left out
    output logic [31:0]     d
);
    if (FMT >= 16) begin : g_int
        logic signed [16:0] p [4*N];
        for (genvar i = 0; i < 4*N; i++) begin : g_product
            logic signed [8:0]  x, y;
            logic signed [16:0] xy;
            assign x    = {FMT == 17 && a[8*i + 7], a[8*i +: 8]};
            assign y    = {FMT == 17 && b[8*i + 7], b[8*i +: 8]};
            assign xy   = x * y;
            assign p[i] = on[i] ? xy : '0;
        end
        logic [31:0] v;
        always_comb begin
            v = '0;
            for (int i = 0; i < 2*N; i++) begin
                v = v + (32'(p[2*i]) + 32'(p[2*i + 1]));
            end
            d = v + c;
        end
    end else begin : g_float
        localparam K = 2*N + 1;
        logic [K-1:0]             s, here, pinf, ninf, nan, lost;
        logic [K-1:0][25:0]       m, q;
        logic signed [11:0]       e [K];
        logic [K-1:0][9:0]        x;        // e + 258, always positive, or 0 for no term: the form the unit holds it in
        logic [9:0]               top;
        logic [26+$clog2(K):0]    v;

        for (genvar i = 0; i < 2*N; i++) begin : g_lane
            if (FMT < 4) begin : g_16
                fedp_lane16 #(.BF(FMT == 3), .A(A)) lane (.a(a[16*i +: 16]), .b(b[16*i +: 16]), .on(on[2*i]),
                    .here(here[i]), .s(s[i]), .m(m[i]), .e(e[i]), .nan(nan[i]), .pinf(pinf[i]), .ninf(ninf[i]));
            end else begin : g_8
                fedp_lane8 #(.BF(FMT == 5), .A(A)) lane (.a(a[16*i +: 16]), .b(b[16*i +: 16]), .on(on[2*i +: 2]),
                    .here(here[i]), .s(s[i]), .m(m[i]), .e(e[i]), .nan(nan[i]), .pinf(pinf[i]), .ninf(ninf[i]));
            end
        end
        assign here[K-1] = c[30:0] != 0;
        assign s[K-1]    = c[31] && here[K-1];
        assign m[K-1]    = 26'({c[30:23] != 0, c[22:0]}) << (A - 23);
        assign e[K-1]    = 12'(c[30:23] == 0 ? 8'd1 : c[30:23]) - 12'd127;
        assign nan[K-1]  = c[30:23] == 8'd255 && c[22:0] != 0;
        assign pinf[K-1] = c == 32'h7f800000;
        assign ninf[K-1] = c == 32'hff800000;

        // The largest exponent, and every term cut to the window below it.
        always_comb begin
            top = '0;
            for (int i = 0; i < K; i++) begin
                if (x[i] > top) begin
                    top = x[i];
                end
            end
        end
        for (genvar i = 0; i < K; i++) begin : g_cut
            logic [9:0] sh;
            assign x[i]    = here[i] ? 10'(e[i] + 12'sd258) : '0;
            assign sh      = top - x[i];
            assign q[i]    = here[i] ? m[i] >> sh : '0;
            assign lost[i] = here[i] && (m[i] & ~(26'h3ffffff << sh)) != 0;
        end
        fedp_sum #(.K(K), .ONES(ONES)) sum (.s(s), .q(q), .v(v));
        fedp_round #(.A(A), .W($bits(v))) round (
            .top(12'(top) - 12'sd258), .v(v), .lost(|lost), .nan(|nan || (|pinf && |ninf)), .pinf(|pinf), .ninf(|ninf), .d(d));
    end
endmodule

// One FP16 or BF16 product, exact.
module fedp_lane16 #(parameter BF = 0, parameter A = 24) (
    input  logic [15:0]        a, b,
    input  logic               on,
    output logic               here, s, nan, pinf, ninf,
    output logic [25:0]        m,
    output logic signed [11:0] e
);
    logic [7:0]  ea, eb;
    logic [9:0]  fa, fb;
    logic [10:0] ma, mb;
    logic [21:0] p;
    logic        amax, bmax, inf;
    assign ea   = BF ? a[14:7] : {3'b0, a[14:10]};
    assign eb   = BF ? b[14:7] : {3'b0, b[14:10]};
    assign fa   = BF ? {a[6:0], 3'b0} : a[9:0];
    assign fb   = BF ? {b[6:0], 3'b0} : b[9:0];
    assign ma   = {ea != 0, fa};
    assign mb   = {eb != 0, fb};
    assign p    = ma * mb;                       // 20 fraction bits
    assign amax = ea == (BF ? 8'd255 : 8'd31);
    assign bmax = eb == (BF ? 8'd255 : 8'd31);
    assign s    = (a[15] ^ b[15]) & on;
    assign here = on && ma != 0 && mb != 0;
    assign m    = 26'(p) << (A - 20);
    assign e    = 12'(ea == 0 ? 8'd1 : ea) + 12'(eb == 0 ? 8'd1 : eb) - (BF ? 12'd254 : 12'd30);
    assign nan  = (amax && fa != 0) || (bmax && fb != 0) || (amax && fa == 0 && mb == 0) || (bmax && fb == 0 && ma == 0);
    assign inf  = (amax && fa == 0) || (bmax && fb == 0);
    assign pinf = inf && !(a[15] ^ b[15]);
    assign ninf = inf &&  (a[15] ^ b[15]);
endmodule

// Two FP8 or BF8 products added in their lane: the one with the smaller exponent is cut 22 bits below the larger
// exponent, the sum is halved into 24 bits, and neither loss is recorded.  Halved, its exponent is one more.  The document
// says that the sum is scaled by 1/2; that its lowest bit is lost is read from the RTL.
module fedp_lane8 #(parameter BF = 0, parameter A = 24) (
    input  logic [15:0]        a, b,
    input  logic [1:0]         on,
    output logic               here, s, nan, pinf, ninf,
    output logic [25:0]        m,
    output logic signed [11:0] e
);
    logic [7:0]         p [2];                   // 6 fraction bits
    logic signed [11:0] x [2];
    logic [1:0]         sg, nz, isnan, isinf;
    for (genvar j = 0; j < 2; j++) begin : g_product
        logic [7:0] u, v;
        logic [4:0] eu, ev;
        logic [2:0] fu, fv;
        logic [3:0] mu, mv;
        assign u  = a[8*j +: 8];
        assign v  = b[8*j +: 8];
        assign eu = BF ? u[6:2] : {1'b0, u[6:3]};
        assign ev = BF ? v[6:2] : {1'b0, v[6:3]};
        assign fu = BF ? {u[1:0], 1'b0} : u[2:0];
        assign fv = BF ? {v[1:0], 1'b0} : v[2:0];
        assign mu = {eu != 0, fu};
        assign mv = {ev != 0, fv};
        assign nz[j] = on[j] && mu != 0 && mv != 0;
        assign p[j]  = on[j] ? mu * mv : '0;
        assign x[j]  = 12'(eu == 0 ? 5'd1 : eu) + 12'(ev == 0 ? 5'd1 : ev) - (BF ? 12'd30 : 12'd14);
        assign sg[j] = u[7] ^ v[7];
        // E4M3 has no infinity, and one NaN of each sign
        assign isnan[j] = BF ? (eu == 31 && fu != 0) || (ev == 31 && fv != 0) || (eu == 31 && mv == 0) || (ev == 31 && mu == 0)
                             : u[6:0] == 7'h7f || v[6:0] == 7'h7f;
        assign isinf[j] = BF && ((eu == 31 && fu == 0) || (ev == 31 && fv == 0));
    end
    logic               hi;                      // the product with the larger exponent, not a zero one beside another
    logic               cancel;
    logic        [11:0] sh;
    logic        [23:0] upper, lower;            // 22 fraction bits
    logic        [24:0] sum;
    assign hi    = !(nz[0] && (!nz[1] || x[0] >= x[1]));
    assign sh    = &nz ? x[hi] - x[!hi] : '0;
    assign upper = {p[hi], 16'b0};
    assign lower = {p[!hi], 16'b0} >> sh;
    assign sum   = sg[0] == sg[1] ? upper + lower : upper >= lower ? upper - lower : lower - upper;
    assign s     = |on && !cancel && (upper >= lower ? sg[hi] : sg[!hi]);   // of a zero term the unit's choice
    assign m     = 26'(sum[24:1]) << (A - 22);
    assign e     = x[hi] + 12'sd1;
    // two products of one exponent that cancel leave no term; of two exponents, a zero with the larger one
    assign cancel = x[0] == x[1] && p[0] == p[1] && sg[0] != sg[1];
    assign here   = |nz && !cancel;
    assign nan   = |isnan;
    assign pinf  = |(isinf & ~sg);
    assign ninf  = |(isinf & sg);
endmodule

// The exact sum of K signed terms in two's complement: W bits hold it, as K 2^26 <= 2^(W - 1).  With ONES it is formed
// as a hardware adder does it, -q = ~q + 1 with the ones added last; lemma `sum` proves the two forms equal.
module fedp_sum #(parameter K = 5, parameter ONES = 0, parameter W = 27 + $clog2(K)) (
    input  logic [K-1:0]       s,
    input  logic [K-1:0][25:0] q,
    output logic [W-1:0]       v
);
    if (ONES) begin : g_ones
        logic [W-1:0] n;
        always_comb begin
            v = '0;
            n = '0;
            for (int i = 0; i < K; i++) begin
                v = v + (s[i] ? ~W'(q[i]) : W'(q[i]));
                n = n + W'(s[i]);
            end
            v = v + n;
        end
    end else begin : g_exact
        always_comb begin
            v = '0;
            for (int i = 0; i < K; i++) begin
                v = s[i] ? v - W'(q[i]) : v + W'(q[i]);
            end
        end
    end
endmodule

// v 2^(top - A), `lost` when smaller bits were cut, as fp32: nearest, ties to even.
module fedp_round #(parameter A = 24, parameter W = 30) (
    input  logic signed [11:0] top,
    input  logic [W-1:0]       v,
    input  logic               lost, nan, pinf, ninf,
    output logic [31:0]        d
);
    logic signed [11:0] k, lsb, drop, sub;
    logic [W-1:0] mag, n;
    logic         neg, half, rest, up;
    logic [33:0]  enc;
    assign neg = v[W-1];
    assign mag = neg ? -v : v;
    always_comb begin
        k = 0;
        for (int i = 0; i < W; i++) begin
            if (mag[i]) begin
                k = 12'(i);
            end
        end
        lsb  = top - 12'(A);                 // mag counts units of 2^lsb
        sub  = -12'sd149 - lsb;              // bits below fp32's smallest subnormal
        drop = k - 12'sd23;                  // bits beyond the 24 of a normal fp32
        if (sub > drop) begin
            drop = sub;
        end
        n    = drop >= 0 ? mag >> drop : mag << (-drop);
        half = drop > 0 && ((mag >> (drop - 12'sd1)) & W'(1)) != 0;
        rest = lost || (drop > 1 && (mag & ~({W{1'b1}} << (drop - 12'sd1))) != 0);
        up   = half && (rest || n[0]);
        // the encodings of the magnitudes of one sign are consecutive: a carry moves to the next exponent
        enc  = (34'(12'(lsb + drop + 12'sd149)) << 23) + 34'(n) + 34'(up);
        if (nan) begin
            d = 32'h7fc00000;
        end else if (pinf || ninf) begin
            d = {ninf, 31'h7f800000};
        end else if (mag == 0) begin
            d = 32'h0;
        end else begin
            d = {neg, enc >= 34'h7f800000 ? 31'h7f800000 : enc[30:0]};
        end
    end
endmodule
