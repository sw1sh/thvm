// The statements prove.sh hands to ABC, for a unit of N words.  Output `o` interleaves two words that must be equal:
// o[2i] and o[2i + 1].
module pairs #(parameter W = 32) (input logic [W-1:0] x, y, output logic [2*W-1:0] o);
    for (genvar i = 0; i < W; i++) begin : g_pair
        assign o[2*i]     = x[i];
        assign o[2*i + 1] = y[i];
    end
endmodule

// The unit as the tensor core instantiates it, with flat ports; `on` has a bit per byte of a and b.
module unit #(parameter N = 2, parameter LAT = 4, parameter LM = 0) (
    input  logic            clk,
    input  logic [32*N-1:0] a, b,
    input  logic [31:0]     c,
    input  logic [4:0]      fmt,
    input  logic [4*N-1:0]  on,
    output logic [31:0]     d
);
    localparam R = VX_tcu_pkg::TCU_MAX_ELT_RATIO;
    logic [N*R-1:0] vld;
    for (genvar i = 0; i < N*R; i++) begin : g_vld
        assign vld[i] = on[i / (R / 4)];
    end
    VX_tcu_fedp_tfr #(.N(N), .LATENCY(LAT), .LANE_MASK(LM)) dut (
        .clk(clk), .reset(1'b0), .enable(1'b1), .vld_mask(vld), .fmt_s(fmt), .fmt_d(5'd0), .a_row(a), .b_col(b), .c_val(c), .d_val(d));
endmodule

// value: after LAT cycles the unit shows the contract's value of the inputs, whatever its registers held and whatever
// enters in the cycles between.
module value #(parameter N = 2, parameter FMT = 2, parameter LAT = 4, parameter LM = 0, parameter A = 24) (
    input  logic            clk,
    input  logic [32*N-1:0] a, b,
    input  logic [31:0]     c,
    input  logic [4*N-1:0]  on,
    output logic [63:0]     o
);
    logic [32*N-1:0] ha [LAT], hb [LAT];
    logic [31:0]     hc [LAT];
    logic [4*N-1:0]  hon [LAT];
    always_ff @(posedge clk) begin
        ha[0]  <= a;
        hb[0]  <= b;
        hc[0]  <= c;
        hon[0] <= on;
        for (int i = 1; i < LAT; i++) begin
            ha[i]  <= ha[i-1];
            hb[i]  <= hb[i-1];
            hc[i]  <= hc[i-1];
            hon[i] <= hon[i-1];
        end
    end
    logic [31:0] x, y;
    unit #(.N(N), .LAT(LAT), .LM(LM)) u (.clk(clk), .a(a), .b(b), .c(c), .fmt(5'(FMT)), .on(LM ? on : '1), .d(x));
    fedp_contract #(.N(N), .FMT(FMT), .A(A), .ONES(1)) k (
        .a(ha[LAT-1]), .b(hb[LAT-1]), .c(hc[LAT-1]), .on(LM ? hon[LAT-1] : '1), .d(y));
    pairs p (.x(x), .y(y), .o(o));
endmodule

// timing: two units that agree on the inputs of the first cycle, and on nothing else, agree LAT cycles later.
module timing #(parameter N = 2, parameter LAT = 4, parameter LM = 0, localparam I = 68*N + 37) (
    input  logic         clk,
    input  logic [I-1:0] same, x, y,
    output logic [63:0]  o
);
    logic first = 1'b1;
    always_ff @(posedge clk) begin
        first <= 1'b0;
    end
    logic [31:0] d [2];
    for (genvar i = 0; i < 2; i++) begin : g_unit
        logic [32*N-1:0] a, b;
        logic [31:0]     c;
        logic [4:0]      fmt;
        logic [4*N-1:0]  on;
        assign {on, fmt, c, b, a} = first ? same : i == 0 ? x : y;
        unit #(.N(N), .LAT(LAT), .LM(LM)) u (.clk(clk), .a(a), .b(b), .c(c), .fmt(fmt), .on(on), .d(d[i]));
    end
    pairs p (.x(d[0]), .y(d[1]), .o(o));
endmodule

// mul: the multiplier of B-bit significands, 11 for the 16-bit formats and 4 for the 8-bit ones.
module mul #(parameter B = 11) (input logic [B-1:0] a, b, output logic [4*B-1:0] o);
    logic [2*B-1:0] x, y;
    VX_tcu_tfr_wmul #(.N(B)) u (.clk(1'b0), .enable(1'b1), .a(a), .b(b), .p(x));
    assign y = a * b;
    pairs #(.W(2*B)) p (.x(x), .y(y), .o(o));
endmodule

// csa42: one column of a 4:2 compressor of W >= M bits.  With m the carry between columns, the four operand bits and the
// carry in are worth the sum bit, the carry bit and the carry out.  Times 2^i and added over the columns below M, the m
// cancel and a + b + c + d = sum + carry mod 2^M.
module csa42 #(parameter W = 30, parameter M = 30) (input logic [W-1:0] a, b, c, d, output logic [6*M+1:0] o);
    logic [W+1:0] s, k;
    VX_csa_42 #(.N(W), .WIDTH_O(W + 2)) u (.a(a), .b(b), .c(c), .d(d), .sum(s), .carry(k));
    logic [M:0]   m;
    logic [3*M:0] x, y;
    assign m[0] = 1'b0;
    for (genvar i = 0; i < M; i++) begin : g_col
        assign m[i+1] = (a[i] & b[i]) | (a[i] & c[i]) | (b[i] & c[i]);
        if (i < M - 1) begin : g_full
            assign x[3*i +: 3] = 3'(a[i]) + 3'(b[i]) + 3'(c[i]) + 3'(d[i]) + 3'(m[i]);
            assign y[3*i +: 3] = 3'(s[i]) + {1'b0, k[i+1], 1'b0} + {1'b0, m[i+1], 1'b0};
        end else begin : g_last   // what leaves the last column is a multiple of 2^M
            assign x[3*i +: 3] = 3'(a[i] ^ b[i] ^ c[i] ^ d[i] ^ m[i]);
            assign y[3*i +: 3] = 3'(s[i]);
        end
    end
    assign x[3*M] = 1'b0;
    assign y[3*M] = k[0];
    pairs #(.W(3*M + 1)) p (.x(x), .y(y), .o(o));
endmodule

// tree: the accumulator's tree wires its compressors to every operand once.  The sum on the other side is taken in the
// tree's own order, six operands at a time.
module tree #(parameter N = 2, localparam W = 27 + $clog2(2*N + 1)) (input logic [2*N+1:0][W-1:0] v, output logic [2*W-1:0] o);
    logic [W-1:0] s, k, t, six;
    VX_csa_tree #(.N(2*N + 2), .W(W), .S(W)) u (.operands(v), .sum(s), .carry(k));
    always_comb begin
        t = '0;
        for (int i = 0; i < 2*N + 2; i += 6) begin
            six = '0;
            for (int j = i; j < i + 6 && j < 2*N + 2; j++) begin
                six = six + v[j];
            end
            t = t + six;
        end
    end
    pairs #(.W(W)) p (.x(s + k), .y(t), .o(o));
endmodule

// acc: past the tree, the accumulator returns sign and magnitude of the sum of the tree's two outputs.
module acc #(parameter N = 2, localparam K = 2*N + 1, localparam W = 27 + $clog2(K)) (
    input logic [K-1:0][W-1:0] v, input logic [K-1:0] st, ng, output logic [2*W+3:0] o);
    logic [W-1:0] mag, r;
    logic         neg, sticky;
    VX_tcu_tfr_acc #(.N(K), .WO(W)) u (.clk(1'b0), .enable(1'b1), .valid_in(1'b1), .req_id(32'd0), .sigs_in(v), .sticky_in(st),
        .fp_negs(ng), .sig_out(mag), .sign_out(neg), .sticky_out(sticky));
    assign r = v[0] + v[1];
    pairs #(.W(W + 2)) p (.x({sticky, neg, mag}), .y({|st, r[W-1], r[W-1] ? -r : r}), .o(o));
endmodule

module count #(parameter N = 2, localparam K = 2*N + 1) (input logic [K-1:0] v, output logic [2*$clog2(K+1)-1:0] o);
    logic [$clog2(K+1)-1:0] n, t;
    VX_popcount #(.N(K)) u (.data_in(v), .data_out(n));
    always_comb begin
        t = '0;
        for (int i = 0; i < K; i++) begin
            t = t + $bits(t)'(v[i]);
        end
    end
    pairs #(.W($clog2(K+1))) p (.x(n), .y(t), .o(o));
endmodule

// sum: the exact sum is the one a hardware adder forms.  Let the adder have reached v with n ones still to add, so that
// v + n is the exact sum so far; after one more term, of either sign, it still is.  For a solver of words, not bits.
module sum #(parameter N = 2, localparam W = 27 + $clog2(2*N + 1)) (input logic [W-1:0] v, n, input logic [25:0] q, output logic [1:0] bad);
    for (genvar s = 0; s < 2; s++) begin : g_sign
        logic [W-1:0] exact, next;
        assign exact  = s ? (v + n) - W'(q) : (v + n) + W'(q);
        assign next   = s ? v + ~W'(q) : v + W'(q);
        assign bad[s] = next + (n + W'(s)) != exact;
    end
endmodule

// largest: the comparison matrix marks the first of the largest exponents.
module largest #(parameter N = 2, localparam K = 2*N + 1) (input logic [K-1:0][9:0] x, output logic [2*K-1:0] o);
    logic [K-1:0] sel, first;
    logic [9:0]   top;
    VX_tcu_tfr_max_exp #(.N(K), .WIDTH(10)) u (.exponents(x), .sel_exp(sel));
    always_comb begin
        top   = x[0];
        first = K'(1);
        for (int i = 1; i < K; i++) begin
            if (x[i] > top) begin
                top   = x[i];
                first = K'(1) << i;
            end
        end
    end
    pairs #(.W(K)) p (.x(sel), .y(first), .o(o));
endmodule

// For the evaluator: the contract alone.
module spec #(parameter N = 2, parameter FMT = 2) (
    input logic [32*N-1:0] a, b, input logic [31:0] c, output logic [31:0] d);
    fedp_contract #(.N(N), .FMT(FMT)) k (.a(a), .b(b), .c(c), .on('1), .d(d));
endmodule
