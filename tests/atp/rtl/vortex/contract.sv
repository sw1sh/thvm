// fedp_contract: what Vortex's fused dot product must return for FP16 and BF16, d = c + sum of a[i] b[i], written from
// section 2.2 of docs/designs/tensor_core_fused_dot_product_unit.md (window of A fraction bits, round to nearest even)
// and not from the RTL.  A term is (-1)^s m 2^(e - A): m has A fraction bits, e is the exponent its fields name, 1
// standing for a zero field.  Every term is cut A bits below the largest e, the cut terms are added exactly and the
// sum is rounded once.
module fedp_contract #(parameter T = 4, parameter A = 24, parameter BF16 = 0, parameter ONES = 0) (
    input  logic [T-1:0][15:0] a, b,
    input  logic [31:0]        c,
    input  logic [T-1:0]       on,   // 0: the lane's product is left out
    output logic [31:0]        d
);
    localparam K = T + 1;
    logic               s [K];
    logic               here [K];
    logic        [25:0] m [K];
    logic signed [11:0] e [K];
    logic        [25:0] q [K];
    logic [K-1:0]       lost, pinf, ninf, nan;

    for (genvar i = 0; i < T; i++) begin : g_product
        logic [7:0]  ea, eb;
        logic [9:0]  fa, fb;
        logic [10:0] ma, mb;
        logic [21:0] p;
        logic        amax, bmax;
        assign ea = BF16 ? a[i][14:7] : {3'b0, a[i][14:10]};
        assign eb = BF16 ? b[i][14:7] : {3'b0, b[i][14:10]};
        assign fa = BF16 ? {a[i][6:0], 3'b0} : a[i][9:0];
        assign fb = BF16 ? {b[i][6:0], 3'b0} : b[i][9:0];
        assign ma = {ea != 0, fa};
        assign mb = {eb != 0, fb};
        assign p  = ma * mb;                       // 20 fraction bits
        assign amax = ea == (BF16 ? 8'd255 : 8'd31);
        assign bmax = eb == (BF16 ? 8'd255 : 8'd31);
        assign s[i]    = (a[i][15] ^ b[i][15]) & on[i];
        assign here[i] = on[i] && ma != 0 && mb != 0;
        assign m[i]    = 26'(p) << (A - 20);
        assign e[i]    = 12'(ea == 0 ? 8'd1 : ea) + 12'(eb == 0 ? 8'd1 : eb) - (BF16 ? 12'd254 : 12'd30);
        assign nan[i]  = (amax && fa != 0) || (bmax && fb != 0) || (amax && fa == 0 && mb == 0) || (bmax && fb == 0 && ma == 0);
        assign pinf[i] = ((amax && fa == 0) || (bmax && fb == 0)) && !(a[i][15] ^ b[i][15]);
        assign ninf[i] = ((amax && fa == 0) || (bmax && fb == 0)) &&  (a[i][15] ^ b[i][15]);
    end
    assign here[T] = c[30:0] != 0;
    assign s[T]    = c[31] && here[T];
    assign m[T]    = 26'({c[30:23] != 0, c[22:0]}) << (A - 23);
    assign e[T]    = 12'(c[30:23] == 0 ? 8'd1 : c[30:23]) - 12'd127;
    assign nan[T]  = c[30:23] == 8'd255 && c[22:0] != 0;
    assign pinf[T] = c[30:0] == 31'h7f800000 && !c[31];
    assign ninf[T] = c[30:0] == 31'h7f800000 &&  c[31];

    // The largest exponent, and every term cut to the window below it.
    logic signed [11:0] top;
    always_comb begin
        top = -12'sd2048;
        for (int i = 0; i < K; i++) begin
            if (here[i] && e[i] > top) begin
                top = e[i];
            end
        end
    end
    for (genvar i = 0; i < K; i++) begin : g_cut
        logic [11:0] sh;
        assign sh      = top - e[i];
        assign q[i]    = here[i] ? m[i] >> sh : '0;
        assign lost[i] = here[i] && (m[i] & ~(26'h3ffffff << sh)) != 0;
    end

    logic        neg;
    logic [29:0] mag;
    logic [K-1:0][25:0] qs;
    logic [K-1:0]       ss;
    for (genvar i = 0; i < K; i++) begin : g_pack
        assign qs[i] = q[i];
        assign ss[i] = s[i];
    end
    fedp_sum #(.K(K), .ONES(ONES)) sum (.s(ss), .q(qs), .neg(neg), .mag(mag));

    fedp_round #(.A(A)) round (
        .top(top), .neg(neg), .mag(mag), .lost(|lost), .nan(|nan || (|pinf && |ninf)), .pinf(|pinf), .ninf(|ninf), .d(d));
endmodule

// The exact sum of K signed terms, as sign and magnitude.  With ONES it is formed as a hardware adder does it,
// -q = ~q + 1 with the ones added last, in 30 bits; lemma `sum` proves the two forms equal.
module fedp_sum #(parameter K = 5, parameter ONES = 0) (
    input  logic [K-1:0]       s,
    input  logic [K-1:0][25:0] q,
    output logic               neg,
    output logic [29:0]        mag
);
    if (ONES) begin : g_ones
        logic [29:0] v, ones;
        always_comb begin
            v = s[0] ? ~30'(q[0]) : 30'(q[0]);
            for (int i = 1; i < K; i++) begin
                v = v + (s[i] ? ~30'(q[i]) : 30'(q[i]));
            end
            ones = '0;
            for (int i = 0; i < K; i++) begin
                ones = ones + 30'(s[i]);
            end
            v   = v + ones;
            neg = v[29];
            mag = neg ? -v : v;
        end
    end else begin : g_exact
        logic signed [31:0] v;
        always_comb begin
            v = 0;
            for (int i = 0; i < K; i++) begin
                v = s[i] ? v - 32'(q[i]) : v + 32'(q[i]);
            end
            neg = v < 0;
            mag = 30'(neg ? -v : v);
        end
    end
endmodule

// (-1)^neg mag 2^(top - A), `lost` when smaller bits were cut, as fp32: nearest, ties to even.
module fedp_round #(parameter A = 24) (
    input  logic signed [11:0] top,
    input  logic               neg,
    input  logic [29:0]        mag,
    input  logic               lost, nan, pinf, ninf,
    output logic [31:0]        d
);
    logic signed [11:0] k, lsb, drop, sub;
    logic [29:0] n;
    logic        half, rest, up;
    logic [33:0] enc;
    always_comb begin
        k = 0;
        for (int i = 0; i < 30; i++) begin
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
        half = drop > 0 && ((mag >> (drop - 12'sd1)) & 30'd1) != 0;
        rest = lost || (drop > 1 && (mag & ~(30'h3fffffff << (drop - 12'sd1))) != 0);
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
